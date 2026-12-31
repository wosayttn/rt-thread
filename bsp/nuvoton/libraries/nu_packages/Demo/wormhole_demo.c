/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(BSP_USING_WHC)

#include <rtthread.h>
#include <rthw.h>
#include <stdint.h>
#include "drv_whc.h"

#undef LOG_TAG
#define LOG_TAG                 "whc.demo"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define USE_WORMHOLE_CHNAME     "whc0-0"
#define WHC_ALLOC_SLOTS         (16U)
#define WHC_MMIO_PA_START       (0x40000000UL)
#define WHC_MMIO_PA_END         (0x5FFFFFFFUL)
#define WHC_DDR_PA_START        (0x80000000UL)

#if defined(RT_ALIGN_SIZE) && (RT_ALIGN_SIZE > 64)
#define WHC_DMA_ALIGN           ((rt_size_t)RT_ALIGN_SIZE)
#else
#define WHC_DMA_ALIGN           (64U)
#endif

typedef enum
{
    evCMD_MEM_ALLOCATE,
    evCMD_MEM_FREE,
    evCMD_MEM_COPY,
    evCMD_DEVMEM_WRITE,
    evCMD_DEVMEM_READ,
    evCMD_MEM_SET
} nu_whc_cmd;

typedef enum
{
    evCMD_REQ,
    evCMD_RESP,
} nu_whc_cmd_type;

#define CMD_TYPE_Pos            (16U)
#define CMD_TYPE_Msk            (3UL << CMD_TYPE_Pos)
#define PACK_MSG_CMD(t, x)      ((((uint32_t)(t) << CMD_TYPE_Pos) & CMD_TYPE_Msk) | (uint32_t)(x))
#define CMD_IS_REQ(m)           ((((m).u32Cmd & CMD_TYPE_Msk) >> CMD_TYPE_Pos) == (uint32_t)evCMD_REQ)
#define CMD_IS_RESP(m)          ((((m).u32Cmd & CMD_TYPE_Msk) >> CMD_TYPE_Pos) == (uint32_t)evCMD_RESP)

typedef struct
{
    union
    {
        nu_whc_msg sMsgBuf;
        struct
        {
            uint32_t u32Cmd;
            uint32_t u32Addr0;
            uint32_t u32Addr1;
            uint32_t u32Size;
        } msg;
    };
} whc_mem;
typedef whc_mem *whc_mem_t;

typedef struct
{
    rt_bool_t in_use;
    uint32_t  pa;
    uint32_t  size;
    void     *va_ptr;
} whc_alloc_slot_t;

static struct rt_semaphore tx_sem;
static struct rt_semaphore rx_sem;
static struct rt_semaphore resp_sem;
static rt_mutex_t          s_tx_mutex  = RT_NULL;
static rt_device_t         device      = RT_NULL;
static volatile rt_bool_t  s_whc_ready = RT_FALSE;
static volatile uint32_t   s_resp_cmd  = 0U;
static volatile uint32_t   s_resp_val  = 0U;
static whc_alloc_slot_t    s_alloc_slots[WHC_ALLOC_SLOTS];

static const char *whc_cmd_name(uint32_t raw_cmd)
{
    switch ((nu_whc_cmd)(raw_cmd & (~CMD_TYPE_Msk)))
    {
    case evCMD_MEM_ALLOCATE: return "MEM_ALLOC";
    case evCMD_MEM_FREE:     return "MEM_FREE";
    case evCMD_MEM_COPY:     return "MEM_COPY";
    case evCMD_DEVMEM_WRITE: return "DEVMEM_WRITE";
    case evCMD_DEVMEM_READ:  return "DEVMEM_READ";
    case evCMD_MEM_SET:      return "MEM_SET";
    default:                 return "UNKNOWN";
    }
}

static rt_err_t whc_tx_complete(rt_device_t dev, void *buffer)
{
    RT_UNUSED(dev);
    RT_UNUSED(buffer);
    return rt_sem_release(&tx_sem);
}

static rt_err_t whc_rx_indicate(rt_device_t dev, rt_size_t size)
{
    RT_UNUSED(dev);
    RT_UNUSED(size);
    return rt_sem_release(&rx_sem);
}

static uint32_t whc_slot_alloc(uint32_t req_size)
{
    rt_base_t level;
    rt_size_t aligned_size;
    rt_ubase_t pa_full;
    void *ptr;
    uint32_t idx;
    int free_idx = -1;

    if (req_size == 0U)
    {
        return 0U;
    }

    level = rt_hw_interrupt_disable();
    for (idx = 0U; idx < WHC_ALLOC_SLOTS; idx++)
    {
        if (!s_alloc_slots[idx].in_use)
        {
            s_alloc_slots[idx].in_use = RT_TRUE;
            free_idx = (int)idx;
            break;
        }
    }
    rt_hw_interrupt_enable(level);

    if (free_idx < 0)
    {
        LOG_W("WHC allocation slot table full");
        return 0U;
    }

    aligned_size = RT_ALIGN(req_size, WHC_DMA_ALIGN);
    ptr = rt_malloc_align(aligned_size, WHC_DMA_ALIGN);
    if (ptr == RT_NULL)
    {
        level = rt_hw_interrupt_disable();
        s_alloc_slots[free_idx].in_use = RT_FALSE;
        rt_hw_interrupt_enable(level);
        return 0U;
    }

    pa_full = VA2PA(ptr);
    if ((pa_full == 0UL) || ((uint64_t)pa_full > 0xFFFFFFFFULL))
    {
        rt_free_align(ptr);
        level = rt_hw_interrupt_disable();
        s_alloc_slots[free_idx].in_use = RT_FALSE;
        rt_hw_interrupt_enable(level);
        return 0U;
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE,
                         ptr,
                         (int)aligned_size);
#endif

    level = rt_hw_interrupt_disable();
    s_alloc_slots[free_idx].pa     = (uint32_t)pa_full;
    s_alloc_slots[free_idx].size   = req_size;
    s_alloc_slots[free_idx].va_ptr = ptr;
    rt_hw_interrupt_enable(level);

    return (uint32_t)pa_full;
}

static rt_err_t whc_slot_free(uint32_t pa)
{
    rt_base_t level;
    void *va_to_free = RT_NULL;
    uint32_t idx;

    if (pa == 0U)
    {
        return -RT_EINVAL;
    }

    level = rt_hw_interrupt_disable();
    for (idx = 0U; idx < WHC_ALLOC_SLOTS; idx++)
    {
        if (s_alloc_slots[idx].in_use && (s_alloc_slots[idx].pa == pa) && (s_alloc_slots[idx].va_ptr != RT_NULL))
        {
            va_to_free                = s_alloc_slots[idx].va_ptr;
            s_alloc_slots[idx].va_ptr = RT_NULL;
            s_alloc_slots[idx].pa     = 0U;
            s_alloc_slots[idx].size   = 0U;
            s_alloc_slots[idx].in_use = RT_FALSE;
            break;
        }
    }
    rt_hw_interrupt_enable(level);

    if (va_to_free == RT_NULL)
    {
        LOG_W("Rejected unknown WHC free PA 0x%08x", (unsigned int)pa);
        return -RT_EINVAL;
    }

    rt_free_align(va_to_free);
    return RT_EOK;
}

static void *whc_translate_ram_range(uint32_t pa, uint32_t size)
{
    uint64_t start = (uint64_t)pa;
    uint64_t end   = start + (uint64_t)size;

    if ((pa == 0U) || (size == 0U) || (end < start))
    {
        return RT_NULL;
    }

    if ((start >= (uint64_t)WHC_DDR_PA_START) && (end <= (uint64_t)DDR_LIMIT_SIZE))
    {
        return (void *)(uintptr_t)PA2VA((rt_ubase_t)pa);
    }

    if ((start >= (uint64_t)REGION_ADDR_SRAM0) &&
        (end <= ((uint64_t)REGION_ADDR_SRAM0 + (uint64_t)REGION_MAXSIZE_SRAM0)))
    {
        return (void *)(uintptr_t)PA2VA((rt_ubase_t)pa);
    }

#if defined(USE_MA35_RTP)
    if ((start >= 0x20000000ULL) && (end <= 0x20040000ULL))
    {
        return (void *)(uintptr_t)pa;
    }
#endif

    return RT_NULL;
}

static volatile uint32_t *whc_translate_devmem_addr(uint32_t pa)
{
    if ((pa == 0U) || ((pa & 0x3U) != 0U))
    {
        return RT_NULL;
    }

    if (((uint64_t)pa >= (uint64_t)WHC_MMIO_PA_START) &&
        (((uint64_t)pa + sizeof(uint32_t) - 1ULL) <= (uint64_t)WHC_MMIO_PA_END))
    {
        return (volatile uint32_t *)(uintptr_t)pa;
    }

    return (volatile uint32_t *)whc_translate_ram_range(pa, (uint32_t)sizeof(uint32_t));
}

static rt_err_t proc_msg(whc_mem_t req, whc_mem_t resp)
{
    uint32_t cmd_id = req->msg.u32Cmd & (~CMD_TYPE_Msk);

    switch ((nu_whc_cmd)cmd_id)
    {
    case evCMD_MEM_ALLOCATE:
        resp->msg.u32Addr0 = whc_slot_alloc(req->msg.u32Size);
        resp->msg.u32Addr1 = 0U;
        resp->msg.u32Size  = (resp->msg.u32Addr0 != 0U) ? req->msg.u32Size : 0U;
        resp->msg.u32Cmd   = PACK_MSG_CMD(evCMD_RESP, evCMD_MEM_ALLOCATE);
        break;

    case evCMD_MEM_FREE:
        (void)whc_slot_free(req->msg.u32Addr0);
        resp->msg.u32Addr0 = req->msg.u32Addr0;
        resp->msg.u32Addr1 = 0U;
        resp->msg.u32Cmd   = PACK_MSG_CMD(evCMD_RESP, evCMD_MEM_FREE);
        resp->msg.u32Size  = 0U;
        break;

    case evCMD_MEM_COPY:
    {
        void *dst_va = whc_translate_ram_range(req->msg.u32Addr0, req->msg.u32Size);
        const void *src_va = whc_translate_ram_range(req->msg.u32Addr1, req->msg.u32Size);

        if ((dst_va == RT_NULL) || (src_va == RT_NULL))
        {
            LOG_W("Rejected invalid WHC COPY range dst=0x%08x src=0x%08x size=%u",
                  (unsigned int)req->msg.u32Addr0,
                  (unsigned int)req->msg.u32Addr1,
                  (unsigned int)req->msg.u32Size);
            return -RT_EINVAL;
        }

        rt_memcpy(dst_va, src_va, req->msg.u32Size);
        resp->msg.u32Cmd   = PACK_MSG_CMD(evCMD_RESP, evCMD_MEM_COPY);
        resp->msg.u32Addr0 = req->msg.u32Addr0;
        resp->msg.u32Addr1 = req->msg.u32Addr1;
        resp->msg.u32Size  = req->msg.u32Size;
        break;
    }

    case evCMD_MEM_SET:
    {
        void *dst_va = whc_translate_ram_range(req->msg.u32Addr0, req->msg.u32Size);

        if (dst_va == RT_NULL)
        {
            LOG_W("Rejected invalid WHC SET range dst=0x%08x size=%u",
                  (unsigned int)req->msg.u32Addr0,
                  (unsigned int)req->msg.u32Size);
            return -RT_EINVAL;
        }

        rt_memset(dst_va, (int)(req->msg.u32Addr1 & 0xFFU), req->msg.u32Size);
        resp->msg.u32Cmd   = PACK_MSG_CMD(evCMD_RESP, evCMD_MEM_SET);
        resp->msg.u32Addr0 = req->msg.u32Addr0;
        resp->msg.u32Addr1 = req->msg.u32Addr1 & 0xFFU;
        resp->msg.u32Size  = req->msg.u32Size;
        break;
    }

    case evCMD_DEVMEM_WRITE:
    {
        volatile uint32_t *reg_va = whc_translate_devmem_addr(req->msg.u32Addr0);

        if (reg_va == RT_NULL)
        {
            LOG_W("Rejected invalid WHC DEVMEM_WRITE PA 0x%08x",
                  (unsigned int)req->msg.u32Addr0);
            return -RT_EINVAL;
        }

        *reg_va            = req->msg.u32Addr1;
        resp->msg.u32Cmd   = PACK_MSG_CMD(evCMD_RESP, evCMD_DEVMEM_WRITE);
        resp->msg.u32Addr0 = 0U;
        resp->msg.u32Addr1 = 0U;
        resp->msg.u32Size  = sizeof(uint32_t);
        break;
    }

    case evCMD_DEVMEM_READ:
    {
        volatile uint32_t *reg_va = whc_translate_devmem_addr(req->msg.u32Addr0);

        if (reg_va == RT_NULL)
        {
            LOG_W("Rejected invalid WHC DEVMEM_READ PA 0x%08x",
                  (unsigned int)req->msg.u32Addr0);
            return -RT_EINVAL;
        }

        resp->msg.u32Cmd   = PACK_MSG_CMD(evCMD_RESP, evCMD_DEVMEM_READ);
        resp->msg.u32Addr0 = *reg_va;
        resp->msg.u32Addr1 = 0U;
        resp->msg.u32Size  = sizeof(uint32_t);
        break;
    }

    default:
        return -RT_ERROR;
    }

    return RT_EOK;
}

static rt_err_t send_msg(whc_mem_t req)
{
    rt_err_t ret = RT_EOK;

    if (!s_whc_ready || (device == RT_NULL) || (s_tx_mutex == RT_NULL) || (req == RT_NULL))
    {
        LOG_W("WHC daemon is not initialized");
        return -RT_EIO;
    }

    ret = rt_mutex_take(s_tx_mutex, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    while (rt_sem_trytake(&tx_sem) == RT_EOK)
    {
    }

    if ((rt_ssize_t)sizeof(nu_whc_msg) != rt_device_write(device, 0, req, sizeof(nu_whc_msg)))
    {
        LOG_E("Failed to send msg.");
        ret = -RT_ERROR;
    }
    else
    {
        ret = rt_sem_take(&tx_sem, rt_tick_from_millisecond(100));
        if (ret != RT_EOK)
        {
            LOG_E("Timeout waiting for WHC TX ACK.");
        }
    }

    (void)rt_mutex_release(s_tx_mutex);
    return ret;
}

static void whc_daemon(void *parameter)
{
    rt_err_t ret;

    RT_UNUSED(parameter);

    device = rt_device_find(USE_WORMHOLE_CHNAME);
    if (device == RT_NULL)
    {
        LOG_E("Cannot find %s", USE_WORMHOLE_CHNAME);
        return;
    }

    s_tx_mutex = rt_mutex_create("whc_mtx", RT_IPC_FLAG_PRIO);
    if (s_tx_mutex == RT_NULL)
    {
        LOG_E("Failed to create WHC TX mutex");
        return;
    }

    ret = rt_sem_init(&tx_sem, "whc_tx", 0, RT_IPC_FLAG_PRIO);
    RT_ASSERT(ret == RT_EOK);

    ret = rt_sem_init(&rx_sem, "whc_rx", 0, RT_IPC_FLAG_PRIO);
    RT_ASSERT(ret == RT_EOK);

    ret = rt_sem_init(&resp_sem, "whc_rsp", 0, RT_IPC_FLAG_PRIO);
    RT_ASSERT(ret == RT_EOK);

    ret = rt_device_set_tx_complete(device, whc_tx_complete);
    RT_ASSERT(ret == RT_EOK);

    ret = rt_device_set_rx_indicate(device, whc_rx_indicate);
    RT_ASSERT(ret == RT_EOK);

    ret = rt_device_open(device, 0);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to open %s (%d)", USE_WORMHOLE_CHNAME, (int)ret);
        return;
    }

    s_whc_ready = RT_TRUE;

    while (1)
    {
        if (rt_sem_take(&rx_sem, RT_WAITING_FOREVER) == RT_EOK)
        {
            nu_whc_msg sNuWhcMsg;
            whc_mem_t psWhcMem = (whc_mem_t)&sNuWhcMsg;

            if (sizeof(nu_whc_msg) != rt_device_read(device, 0, psWhcMem, sizeof(nu_whc_msg)))
            {
                continue;
            }

            if (CMD_IS_REQ(psWhcMem->msg))
            {
                nu_whc_msg sNuWhcMsg_Resp;

                rt_memset(&sNuWhcMsg_Resp, 0, sizeof(sNuWhcMsg_Resp));
                if (proc_msg((whc_mem_t)&sNuWhcMsg, (whc_mem_t)&sNuWhcMsg_Resp) == RT_EOK)
                {
                    (void)send_msg((whc_mem_t)&sNuWhcMsg_Resp);
                }
            }
            else if (CMD_IS_RESP(psWhcMem->msg))
            {
                s_resp_cmd = psWhcMem->msg.u32Cmd;
                s_resp_val = psWhcMem->msg.u32Addr0;
                (void)rt_sem_release(&resp_sem);
                LOG_I("RX RESP [%s] (cmd=0x%08x) val/addr0=0x%08x addr1=0x%08x size=%u",
                      whc_cmd_name(psWhcMem->msg.u32Cmd),
                      (unsigned int)psWhcMem->msg.u32Cmd,
                      (unsigned int)psWhcMem->msg.u32Addr0,
                      (unsigned int)psWhcMem->msg.u32Addr1,
                      (unsigned int)psWhcMem->msg.u32Size);
            }
        }
    }
}

static int wormhole_app(void)
{
    rt_err_t result;
    rt_thread_t thread;

    thread = rt_thread_create("whcD", whc_daemon, RT_NULL, 2048, 25, 20);
    if (thread != RT_NULL)
    {
        result = rt_thread_startup(thread);
        RT_ASSERT(result == RT_EOK);
    }

    return 0;
}
INIT_COMPONENT_EXPORT(wormhole_app);

void *whc_malloc(uint32_t u32Size)
{
    whc_mem sWhcMem;

    rt_memset(&sWhcMem, 0, sizeof(sWhcMem));
    sWhcMem.msg.u32Cmd  = PACK_MSG_CMD(evCMD_REQ, evCMD_MEM_ALLOCATE);
    sWhcMem.msg.u32Size = u32Size;

    (void)send_msg(&sWhcMem);
    return RT_NULL;
}
RTM_EXPORT(whc_malloc);

void *whc_memcpy(void *pvDst, void *pvSrc, uint32_t u32Size)
{
    whc_mem sWhcMem;

    rt_memset(&sWhcMem, 0, sizeof(sWhcMem));
    sWhcMem.msg.u32Cmd   = PACK_MSG_CMD(evCMD_REQ, evCMD_MEM_COPY);
    sWhcMem.msg.u32Addr0 = (uint32_t)VA2PA(pvDst);
    sWhcMem.msg.u32Addr1 = (uint32_t)VA2PA(pvSrc);
    sWhcMem.msg.u32Size  = u32Size;

    (void)send_msg(&sWhcMem);
    return RT_NULL;
}
RTM_EXPORT(whc_memcpy);

static rt_err_t whc_devmem_write_sync(void *pvaddr, uint32_t u32value)
{
    whc_mem sWhcMem;
    rt_err_t ret;

    rt_memset(&sWhcMem, 0, sizeof(sWhcMem));
    sWhcMem.msg.u32Cmd   = PACK_MSG_CMD(evCMD_REQ, evCMD_DEVMEM_WRITE);
    sWhcMem.msg.u32Addr0 = (uint32_t)VA2PA(pvaddr);
    sWhcMem.msg.u32Addr1 = u32value;
    sWhcMem.msg.u32Size  = sizeof(uint32_t);

    while (rt_sem_trytake(&resp_sem) == RT_EOK)
    {
    }

    ret = send_msg(&sWhcMem);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = rt_sem_take(&resp_sem, rt_tick_from_millisecond(500));
    if (ret != RT_EOK)
    {
        LOG_W("Timeout waiting for WHC DEVMEM_WRITE response on %s (is peer whcD running?)",
              USE_WORMHOLE_CHNAME);
        return -RT_ETIMEOUT;
    }

    return RT_EOK;
}

uint32_t whc_devmem_write(void *pvaddr, uint32_t u32value)
{
    (void)whc_devmem_write_sync(pvaddr, u32value);
    return 0U;
}
RTM_EXPORT(whc_devmem_write);

static rt_err_t whc_devmem_read_sync(void *pvaddr, uint32_t *pu32OutVal)
{
    whc_mem sWhcMem;
    rt_err_t ret;

    rt_memset(&sWhcMem, 0, sizeof(sWhcMem));
    sWhcMem.msg.u32Cmd   = PACK_MSG_CMD(evCMD_REQ, evCMD_DEVMEM_READ);
    sWhcMem.msg.u32Addr0 = (uint32_t)VA2PA(pvaddr);
    sWhcMem.msg.u32Addr1 = 0U;
    sWhcMem.msg.u32Size  = sizeof(uint32_t);

    while (rt_sem_trytake(&resp_sem) == RT_EOK)
    {
    }

    ret = send_msg(&sWhcMem);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = rt_sem_take(&resp_sem, rt_tick_from_millisecond(500));
    if (ret != RT_EOK)
    {
        LOG_W("Timeout waiting for WHC DEVMEM_READ response on %s (is peer whcD running?)",
              USE_WORMHOLE_CHNAME);
        return -RT_ETIMEOUT;
    }

    if (pu32OutVal != RT_NULL)
    {
        *pu32OutVal = s_resp_val;
    }

    return RT_EOK;
}

uint32_t whc_devmem_read(void *pvaddr)
{
    uint32_t val = 0U;

    (void)whc_devmem_read_sync(pvaddr, &val);
    return val;
}
RTM_EXPORT(whc_devmem_read);

static void whc_devmem_usage(void)
{
    rt_kprintf("Usage:\n");
    rt_kprintf("  nu_whc_devmem <addr>          - Read 32-bit MMIO register via WHC peer core\n");
    rt_kprintf("  nu_whc_devmem <addr> <value>  - Write 32-bit MMIO register via WHC peer core and read back\n");
    rt_kprintf("Notes:\n");
    rt_kprintf("  - <addr> must be 4-byte aligned physical MMIO address in [0x%08x..0x%08x]\n",
               (unsigned int)WHC_MMIO_PA_START, (unsigned int)WHC_MMIO_PA_END);
    rt_kprintf("  - Peer core WHC daemon ('whcD' on %s) must be running (e.g. nu_rtp_load_run)\n",
               USE_WORMHOLE_CHNAME);
    rt_kprintf("Examples:\n");
    rt_kprintf("  nu_whc_devmem 0x40460000\n");
    rt_kprintf("  nu_whc_devmem 0x40460000 0x12345678\n");
}

void whc_devmem(int argc, char *argv[])
{
    unsigned int u32Addr = 0U;
    unsigned int value   = 0U;
    unsigned int mode    = 0U;
    uint32_t read_val    = 0U;
    rt_err_t ret;

    if (!s_whc_ready)
    {
        LOG_W("WHC daemon is not initialized");
        return;
    }

    if ((argc < 2) || (argc > 3))
    {
        whc_devmem_usage();
        return;
    }

    if (argc == 3)
    {
        if (rt_sscanf(argv[2], "0x%x", &value) != 1)
        {
            whc_devmem_usage();
            return;
        }
        mode = 1U;
    }

    if (rt_sscanf(argv[1], "0x%x", &u32Addr) != 1)
    {
        whc_devmem_usage();
        return;
    }
    if ((u32Addr & 0x3U) != 0U)
    {
        rt_kprintf("[whc_devmem] invalid address 0x%08x (must be 4-byte aligned)\n", u32Addr);
        whc_devmem_usage();
        return;
    }

    if (mode != 0U)
    {
        rt_kprintf("[whc_devmem] TX REQ (%s) -> peer: WRITE [0x%08x] = 0x%08x\n",
                   USE_WORMHOLE_CHNAME, u32Addr, value);
        ret = whc_devmem_write_sync((void *)(uintptr_t)u32Addr, (uint32_t)value);
        if (ret != RT_EOK)
        {
            rt_kprintf("[whc_devmem] WRITE FAILED (%d): [0x%08x]\n", (int)ret, u32Addr);
            return;
        }
        rt_kprintf("[whc_devmem] WRITE OK: [0x%08x] = 0x%08x\n", u32Addr, value);
    }

    rt_kprintf("[whc_devmem] TX REQ (%s) -> peer: READ  [0x%08x]\n",
               USE_WORMHOLE_CHNAME, u32Addr);
    ret = whc_devmem_read_sync((void *)(uintptr_t)u32Addr, &read_val);
    if (ret == RT_EOK)
    {
        rt_kprintf("[whc_devmem] READ  OK: [0x%08x] = 0x%08x (via %s)\n",
                   u32Addr, (unsigned int)read_val, USE_WORMHOLE_CHNAME);
    }
    else
    {
        rt_kprintf("[whc_devmem] READ  FAILED (%d): no response from peer on %s\n",
                   (int)ret, USE_WORMHOLE_CHNAME);
    }
}
MSH_CMD_EXPORT_ALIAS(whc_devmem, nu_whc_devmem, read/write peer MMIO register via WHC: nu_whc_devmem <addr> [value]);

#endif /* defined(BSP_USING_WHC) */
