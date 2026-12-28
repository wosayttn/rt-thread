/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_GFX)

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_sys.h"
#include "drv_gfx.h"
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>
#include <stdarg.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.gfx"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#ifndef BSP_GFX_POOL_SIZE
#define BSP_GFX_POOL_SIZE       0x00800000U
#endif
#define GFX_POOL_MIN_SIZE       0x00200000U
#define GFX_POOL_ALIGN          4096U

#ifndef RT_INT32_MAX
#define RT_INT32_MAX            0x7FFFFFFF
#endif

#if defined(__GNUC__) || defined(__ARMCC_VERSION)
#define NU_GFX_NOINLINE         __attribute__((noinline))
#else
#define NU_GFX_NOINLINE
#endif

#define REG_SYS_CHIPCFG         (SYS_BASE + 0x1F4UL)
#define SYS_CHIPCFG_MMDIS_BIT   (1U << 7)

#define GFX_REG_HI_INTR_ACK     0x00010UL
#define GFX_REG_HI_CHIP_IDENT   0x00018UL
#define GFX_REG_HI_CHIP_FEATURE 0x0001CUL
#define GFX_REG_HI_CHIP_MODEL   0x00020UL
#define GFX_REG_HI_CHIP_REV     0x00024UL
#define GFX_REG_HI_CHIP_DATE    0x00028UL
#define GFX_REG_HI_CHIP_TIME    0x0002CUL
#define GFX_REG_HI_CUSTOMER_ID  0x00030UL
#define GFX_REG_HI_MINOR_FEAT_0 0x00034UL
#define GFX_REG_HI_MINOR_FEAT_1 0x00074UL
#define GFX_REG_HI_MINOR_FEAT_2 0x00084UL
#define GFX_REG_HI_MINOR_FEAT_3 0x00088UL
#define GFX_REG_HI_PRODUCT_ID   0x000A8UL
#define GFX_REG_HI_ECO_ID       0x000E8UL

/* Types / Structures ---------------------------------------------------------*/
struct nu_gfx_dev
{
    struct rt_device      parent;
    rt_ubase_t            reg_base;
    IRQn_Type             irqn;
    rt_uint32_t           rst_idx;
    void                 *pool_buf;
    rt_uint32_t           pool_size;
    struct nu_gfx_hw_info hw_info;
    rt_mutex_t            gpu_mutex;
    rt_mutex_t            mem_mutex;
    rt_mutex_t            ctx_mutex;
    rt_mutex_t            print_mutex;
    rt_sem_t              idle_sem;
    volatile rt_uint32_t  irq_count;
    volatile rt_uint32_t  last_intr_ack;
    rt_bool_t             initialized;
};

/* Static Function Prototypes ------------------------------------------------*/
#if defined(USE_MA35_AARCH64)
extern void ma35_tzs_unlock(void);
#endif
int sysprintf(const char *fmt, ...);

static rt_uint32_t nu_gfx_read_reg(rt_ubase_t reg_base, rt_uint32_t offset);
static void nu_gfx_read_hw_info(rt_ubase_t reg_base, struct nu_gfx_hw_info *hw_info);
static rt_int32_t nu_gfx_ms_to_ticks(unsigned int timeout_ms);
static int nu_gfx_mutex_lock(rt_mutex_t mtx, unsigned int timeout_ms);
static int nu_gfx_mutex_unlock(rt_mutex_t mtx);
static int nu_gfx_isr_vprintf(const char *fmt, va_list args);
static int nu_gfx_thread_vprintf(const char *fmt, va_list args);

static int nu_gfx_osal_lock_gpu(unsigned int timeout_ms);
static int nu_gfx_osal_unlock_gpu(void);
static int nu_gfx_osal_lock_mem(unsigned int timeout_ms);
static int nu_gfx_osal_unlock_mem(void);
static int nu_gfx_osal_lock_ctx(unsigned int timeout_ms);
static int nu_gfx_osal_unlock_ctx(void);
static int nu_gfx_osal_wait_gpu_idle(unsigned int timeout_ms);

static void *nu_gfx_cacheable_va(const void *addr);
static void nu_gfx_cleanup_ipc(void);
static void nu_gfx_isr(int vector, void *param);

static rt_err_t nu_gfx_dev_init(rt_device_t dev);
static rt_err_t nu_gfx_dev_open(rt_device_t dev, rt_uint16_t oflag);
static rt_err_t nu_gfx_dev_close(rt_device_t dev);
static rt_err_t nu_gfx_dev_control(rt_device_t dev, int cmd, void *args);

/* Static Variables ----------------------------------------------------------*/
static struct nu_gfx_dev s_gfx_dev =
{
    .reg_base      = (rt_ubase_t)GFX_BASE,
    .irqn          = GFX_IRQn,
    .rst_idx       = GFX_RST,
    .pool_buf      = RT_NULL,
    .pool_size     = BSP_GFX_POOL_SIZE,
    .hw_info       = { 0 },
    .gpu_mutex     = RT_NULL,
    .mem_mutex     = RT_NULL,
    .ctx_mutex     = RT_NULL,
    .print_mutex   = RT_NULL,
    .idle_sem      = RT_NULL,
    .irq_count     = 0U,
    .last_intr_ack = 0U,
    .initialized   = RT_FALSE,
};

static const gfx_osal_ops_t s_gfx_rtt_osal_ops =
{
    .lock_gpu      = nu_gfx_osal_lock_gpu,
    .unlock_gpu    = nu_gfx_osal_unlock_gpu,
    .lock_mem      = nu_gfx_osal_lock_mem,
    .unlock_mem    = nu_gfx_osal_unlock_mem,
    .lock_ctx      = nu_gfx_osal_lock_ctx,
    .unlock_ctx    = nu_gfx_osal_unlock_ctx,
    .wait_gpu_idle = nu_gfx_osal_wait_gpu_idle,
};

#if defined(RT_USING_DEVICE_OPS)
static const struct rt_device_ops s_gfx_dev_ops =
{
    .init    = nu_gfx_dev_init,
    .open    = nu_gfx_dev_open,
    .close   = nu_gfx_dev_close,
    .read    = RT_NULL,
    .write   = RT_NULL,
    .control = nu_gfx_dev_control,
};
#endif

/* Functions Implementation --------------------------------------------------*/
static rt_uint32_t nu_gfx_read_reg(rt_ubase_t reg_base, rt_uint32_t offset)
{
    return *((volatile rt_uint32_t *)(reg_base + (rt_ubase_t)offset));
}

static void nu_gfx_read_hw_info(rt_ubase_t reg_base, struct nu_gfx_hw_info *hw_info)
{
    hw_info->chip_identity   = nu_gfx_read_reg(reg_base, GFX_REG_HI_CHIP_IDENT);
    hw_info->chip_features   = nu_gfx_read_reg(reg_base, GFX_REG_HI_CHIP_FEATURE);
    hw_info->chip_model      = nu_gfx_read_reg(reg_base, GFX_REG_HI_CHIP_MODEL);
    hw_info->chip_rev        = nu_gfx_read_reg(reg_base, GFX_REG_HI_CHIP_REV);
    hw_info->chip_date       = nu_gfx_read_reg(reg_base, GFX_REG_HI_CHIP_DATE);
    hw_info->chip_time       = nu_gfx_read_reg(reg_base, GFX_REG_HI_CHIP_TIME);
    hw_info->customer_id     = nu_gfx_read_reg(reg_base, GFX_REG_HI_CUSTOMER_ID);
    hw_info->minor_features0 = nu_gfx_read_reg(reg_base, GFX_REG_HI_MINOR_FEAT_0);
    hw_info->minor_features1 = nu_gfx_read_reg(reg_base, GFX_REG_HI_MINOR_FEAT_1);
    hw_info->minor_features2 = nu_gfx_read_reg(reg_base, GFX_REG_HI_MINOR_FEAT_2);
    hw_info->minor_features3 = nu_gfx_read_reg(reg_base, GFX_REG_HI_MINOR_FEAT_3);
    hw_info->product_id      = nu_gfx_read_reg(reg_base, GFX_REG_HI_PRODUCT_ID);
    hw_info->eco_id          = nu_gfx_read_reg(reg_base, GFX_REG_HI_ECO_ID);
}

static rt_int32_t nu_gfx_ms_to_ticks(unsigned int timeout_ms)
{
    rt_tick_t raw_ticks;

    if (timeout_ms == GFX_OSAL_WAIT_FOREVER)
    {
        return RT_WAITING_FOREVER;
    }

    if (timeout_ms == 0U)
    {
        return RT_WAITING_NO;
    }

    if (timeout_ms > (unsigned int)RT_INT32_MAX)
    {
        timeout_ms = (unsigned int)RT_INT32_MAX;
    }

    raw_ticks = rt_tick_from_millisecond((rt_int32_t)timeout_ms);
    if (raw_ticks == 0U)
    {
        raw_ticks = 1U;
    }
    if (raw_ticks >= (RT_TICK_MAX / 2U))
    {
        raw_ticks = (RT_TICK_MAX / 2U) - 1U;
    }

    return (rt_int32_t)raw_ticks;
}

static int nu_gfx_mutex_lock(rt_mutex_t mtx, unsigned int timeout_ms)
{
    if (mtx == RT_NULL)
    {
        return -1;
    }

    if ((rt_thread_self() == RT_NULL) || (rt_interrupt_get_nest() != 0))
    {
        return 0;
    }

    return (rt_mutex_take(mtx, nu_gfx_ms_to_ticks(timeout_ms)) == RT_EOK) ? 0 : -1;
}

static int nu_gfx_mutex_unlock(rt_mutex_t mtx)
{
    if (mtx == RT_NULL)
    {
        return -1;
    }

    if ((rt_thread_self() == RT_NULL) || (rt_interrupt_get_nest() != 0))
    {
        return 0;
    }

    return (rt_mutex_release(mtx) == RT_EOK) ? 0 : -1;
}

static int nu_gfx_osal_lock_gpu(unsigned int timeout_ms)
{
    return nu_gfx_mutex_lock(s_gfx_dev.gpu_mutex, timeout_ms);
}

static int nu_gfx_osal_unlock_gpu(void)
{
    return nu_gfx_mutex_unlock(s_gfx_dev.gpu_mutex);
}

static int nu_gfx_osal_lock_mem(unsigned int timeout_ms)
{
    return nu_gfx_mutex_lock(s_gfx_dev.mem_mutex, timeout_ms);
}

static int nu_gfx_osal_unlock_mem(void)
{
    return nu_gfx_mutex_unlock(s_gfx_dev.mem_mutex);
}

static int nu_gfx_osal_lock_ctx(unsigned int timeout_ms)
{
    return nu_gfx_mutex_lock(s_gfx_dev.ctx_mutex, timeout_ms);
}

static int nu_gfx_osal_unlock_ctx(void)
{
    return nu_gfx_mutex_unlock(s_gfx_dev.ctx_mutex);
}

static int nu_gfx_osal_wait_gpu_idle(unsigned int timeout_ms)
{
    if (s_gfx_dev.idle_sem == RT_NULL)
    {
        return -1;
    }

    if ((rt_thread_self() == RT_NULL) || (rt_interrupt_get_nest() != 0))
    {
        return 0;
    }

    if (rt_sem_take(s_gfx_dev.idle_sem, RT_WAITING_NO) == RT_EOK)
    {
        return 0;
    }

    if (timeout_ms == 0U)
    {
        return -1;
    }

    return (rt_sem_take(s_gfx_dev.idle_sem, nu_gfx_ms_to_ticks(timeout_ms)) == RT_EOK) ? 0 : -1;
}

static void *nu_gfx_cacheable_va(const void *addr)
{
    rt_ubase_t va = (rt_ubase_t)addr;

#if !defined(USE_MA35_RTP)
    if ((va >= NONCACHE_BASE) && (va <= NONCACHE_END))
    {
        va -= (rt_ubase_t)UNCACHEABLE;
    }
#endif

    return (void *)va;
}

rt_weak void dcache_clean_by_mva(void const *addr, size_t len)
{
#if defined(RT_USING_CACHE)
    if ((addr != RT_NULL) && (len > 0U))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, nu_gfx_cacheable_va(addr), (int)len);
    }
#else
    RT_UNUSED(addr);
    RT_UNUSED(len);
#endif
}

rt_weak void dcache_invalidate_by_mva(void const *addr, size_t len)
{
#if defined(RT_USING_CACHE)
    if ((addr != RT_NULL) && (len > 0U))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, nu_gfx_cacheable_va(addr), (int)len);
    }
#else
    RT_UNUSED(addr);
    RT_UNUSED(len);
#endif
}

rt_weak void dcache_clean_invalidate_by_mva(void const *addr, size_t len)
{
#if defined(RT_USING_CACHE)
    if ((addr != RT_NULL) && (len > 0U))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE,
                             nu_gfx_cacheable_va(addr),
                             (int)len);
    }
#else
    RT_UNUSED(addr);
    RT_UNUSED(len);
#endif
}

static int nu_gfx_isr_vprintf(const char *fmt, va_list args)
{
    static char s_isr_log_buf[128];
    rt_base_t level;
    int len;

    level = rt_hw_interrupt_disable();
    len = rt_vsnprintf(s_isr_log_buf, sizeof(s_isr_log_buf), fmt, args);
    if (len > 0)
    {
        rt_kprintf("%s", s_isr_log_buf);
    }
    rt_hw_interrupt_enable(level);

    return len;
}

NU_GFX_NOINLINE static int nu_gfx_thread_vprintf(const char *fmt, va_list args)
{
    char log_buf[512];
    rt_bool_t locked = RT_FALSE;
    int len;

    if ((s_gfx_dev.print_mutex != RT_NULL) && (rt_thread_self() != RT_NULL))
    {
        if (rt_mutex_take(s_gfx_dev.print_mutex, RT_WAITING_FOREVER) == RT_EOK)
        {
            locked = RT_TRUE;
        }
    }

    len = rt_vsnprintf(log_buf, sizeof(log_buf), fmt, args);
    if (len > 0)
    {
        rt_size_t msg_len = (rt_size_t)len;

        if (msg_len >= sizeof(log_buf))
        {
            msg_len = sizeof(log_buf) - 1U;
        }
        log_buf[msg_len] = '\0';

        if (rt_strncmp(log_buf, "[GFXLIB_ERR] ", 13) == 0)
        {
            while ((msg_len > 13U) &&
                   ((log_buf[msg_len - 1U] == '\r') || (log_buf[msg_len - 1U] == '\n')))
            {
                log_buf[--msg_len] = '\0';
            }
            LOG_E("%s", &log_buf[13]);
        }
        else if (rt_strncmp(log_buf, "[GFX] ", 6) == 0)
        {
            while ((msg_len > 6U) &&
                   ((log_buf[msg_len - 1U] == '\r') || (log_buf[msg_len - 1U] == '\n')))
            {
                log_buf[--msg_len] = '\0';
            }
            LOG_W("%s", &log_buf[6]);
        }
        else if (rt_strncmp(log_buf, "[GFXLIB] ", 9) == 0)
        {
            while ((msg_len > 9U) &&
                   ((log_buf[msg_len - 1U] == '\r') || (log_buf[msg_len - 1U] == '\n')))
            {
                log_buf[--msg_len] = '\0';
            }
            LOG_I("%s", &log_buf[9]);
        }
        else
        {
            rt_kprintf("%s", log_buf);
        }
    }

    if (locked)
    {
        (void)rt_mutex_release(s_gfx_dev.print_mutex);
    }

    return len;
}

rt_weak int sysprintf(const char *fmt, ...)
{
    va_list args;
    int len;

    if (fmt == RT_NULL)
    {
        return 0;
    }

    va_start(args, fmt);
    if (rt_interrupt_get_nest() != 0)
    {
        len = nu_gfx_isr_vprintf(fmt, args);
    }
    else
    {
        len = nu_gfx_thread_vprintf(fmt, args);
    }
    va_end(args);

    return len;
}

static void nu_gfx_isr(int vector, void *param)
{
    struct nu_gfx_dev *gfx_dev = (struct nu_gfx_dev *)param;
    rt_uint32_t ack;

    RT_UNUSED(vector);

    if (gfx_dev == RT_NULL)
    {
        gfx_dev = &s_gfx_dev;
    }

    ack = *((volatile rt_uint32_t *)(gfx_dev->reg_base + GFX_REG_HI_INTR_ACK));
    gfx_dev->last_intr_ack = ack;
    gfx_dev->irq_count++;

    if ((gfx_dev->idle_sem != RT_NULL) && (rt_thread_self() != RT_NULL))
    {
        (void)rt_sem_release(gfx_dev->idle_sem);
    }
}

rt_bool_t nu_gfx_is_initialized(void)
{
    return s_gfx_dev.initialized;
}

rt_err_t nu_gfx_get_info(struct nu_gfx_info *info)
{
    if (info == RT_NULL)
    {
        return -RT_EINVAL;
    }

    if (!s_gfx_dev.initialized)
    {
        return -RT_ERROR;
    }

    info->pool_vaddr      = s_gfx_dev.pool_buf;
    info->pool_paddr      = (rt_uint32_t)VA2PA(s_gfx_dev.pool_buf);
    info->pool_size       = s_gfx_dev.pool_size;
    info->chip_identity   = s_gfx_dev.hw_info.chip_identity;
    info->chip_model      = s_gfx_dev.hw_info.chip_model;
    info->chip_rev        = s_gfx_dev.hw_info.chip_rev;
    info->chip_date       = s_gfx_dev.hw_info.chip_date;
    info->chip_time       = s_gfx_dev.hw_info.chip_time;
    info->product_id      = s_gfx_dev.hw_info.product_id;
    info->customer_id     = s_gfx_dev.hw_info.customer_id;
    info->eco_id          = s_gfx_dev.hw_info.eco_id;
    info->chip_features   = s_gfx_dev.hw_info.chip_features;
    info->minor_features0 = s_gfx_dev.hw_info.minor_features0;
    info->minor_features1 = s_gfx_dev.hw_info.minor_features1;
    info->minor_features2 = s_gfx_dev.hw_info.minor_features2;
    info->minor_features3 = s_gfx_dev.hw_info.minor_features3;

    return RT_EOK;
}

rt_err_t nu_gfx_get_hw_info(struct nu_gfx_hw_info *hw_info)
{
    if (hw_info == RT_NULL)
    {
        return -RT_EINVAL;
    }

    if (!s_gfx_dev.initialized)
    {
        return -RT_ERROR;
    }

    nu_gfx_read_hw_info(s_gfx_dev.reg_base, &s_gfx_dev.hw_info);
    *hw_info = s_gfx_dev.hw_info;

    return RT_EOK;
}

rt_err_t nu_gfx_reset_irq_stat(void)
{
    rt_base_t level;

    if (!s_gfx_dev.initialized)
    {
        return -RT_ERROR;
    }

    level = rt_hw_interrupt_disable();
    s_gfx_dev.irq_count     = 0U;
    s_gfx_dev.last_intr_ack = 0U;
    rt_hw_interrupt_enable(level);

    return RT_EOK;
}

rt_err_t nu_gfx_get_irq_stat(struct nu_gfx_irq_stat *stat)
{
    rt_base_t level;

    if (stat == RT_NULL)
    {
        return -RT_EINVAL;
    }

    if (!s_gfx_dev.initialized)
    {
        return -RT_ERROR;
    }

    level = rt_hw_interrupt_disable();
    stat->irq_count     = s_gfx_dev.irq_count;
    stat->last_intr_ack = s_gfx_dev.last_intr_ack;
    rt_hw_interrupt_enable(level);

    return RT_EOK;
}

rt_err_t nu_gfx_drain_gpu_idle(void)
{
    if ((!s_gfx_dev.initialized) || (s_gfx_dev.idle_sem == RT_NULL))
    {
        return -RT_ERROR;
    }

    if ((rt_thread_self() != RT_NULL) && (rt_interrupt_get_nest() == 0))
    {
        while (rt_sem_take(s_gfx_dev.idle_sem, RT_WAITING_NO) == RT_EOK)
        {
        }
    }

    return RT_EOK;
}

rt_err_t nu_gfx_wait_gpu_idle(rt_uint32_t timeout_ms)
{
    if (!s_gfx_dev.initialized)
    {
        return -RT_ERROR;
    }

    return (nu_gfx_osal_wait_gpu_idle((unsigned int)timeout_ms) == 0) ? RT_EOK : -RT_ETIMEOUT;
}

rt_err_t nu_gfx_lock_print(rt_uint32_t timeout_ms)
{
    if (s_gfx_dev.print_mutex == RT_NULL)
    {
        return -RT_ERROR;
    }

    return (nu_gfx_mutex_lock(s_gfx_dev.print_mutex, (unsigned int)timeout_ms) == 0) ? RT_EOK : -RT_ETIMEOUT;
}

rt_err_t nu_gfx_unlock_print(void)
{
    if (s_gfx_dev.print_mutex == RT_NULL)
    {
        return -RT_ERROR;
    }

    return (nu_gfx_mutex_unlock(s_gfx_dev.print_mutex) == 0) ? RT_EOK : -RT_ERROR;
}

static rt_err_t nu_gfx_dev_init(rt_device_t dev)
{
    RT_ASSERT(dev != RT_NULL);
    return RT_EOK;
}

static rt_err_t nu_gfx_dev_open(rt_device_t dev, rt_uint16_t oflag)
{
    struct nu_gfx_dev *gfx_dev = (struct nu_gfx_dev *)dev;

    RT_ASSERT(gfx_dev != RT_NULL);
    RT_UNUSED(oflag);

    if (!gfx_dev->initialized)
    {
        return -RT_ERROR;
    }

    return RT_EOK;
}

static rt_err_t nu_gfx_dev_close(rt_device_t dev)
{
    RT_ASSERT(dev != RT_NULL);
    return RT_EOK;
}

static rt_err_t nu_gfx_dev_control(rt_device_t dev, int cmd, void *args)
{
    rt_err_t ret = RT_EOK;

    RT_ASSERT(dev != RT_NULL);

    switch (cmd)
    {
    case NU_GFX_CTRL_GET_INFO:
        ret = nu_gfx_get_info((struct nu_gfx_info *)args);
        break;

    case NU_GFX_CTRL_RESET_IRQ_STAT:
        ret = nu_gfx_reset_irq_stat();
        break;

    case NU_GFX_CTRL_GET_IRQ_STAT:
        ret = nu_gfx_get_irq_stat((struct nu_gfx_irq_stat *)args);
        break;

    case NU_GFX_CTRL_WAIT_IDLE:
        if (args == RT_NULL)
        {
            ret = -RT_EINVAL;
        }
        else
        {
            ret = nu_gfx_wait_gpu_idle(*((rt_uint32_t *)args));
        }
        break;

    case NU_GFX_CTRL_DRAIN_IDLE:
        ret = nu_gfx_drain_gpu_idle();
        break;

    case NU_GFX_CTRL_GET_HW_INFO:
        ret = nu_gfx_get_hw_info((struct nu_gfx_hw_info *)args);
        break;

    default:
        ret = -RT_ENOSYS;
        break;
    }

    return ret;
}

static void nu_gfx_cleanup_ipc(void)
{
    if (s_gfx_dev.idle_sem != RT_NULL)
    {
        rt_sem_delete(s_gfx_dev.idle_sem);
        s_gfx_dev.idle_sem = RT_NULL;
    }
    if (s_gfx_dev.print_mutex != RT_NULL)
    {
        rt_mutex_delete(s_gfx_dev.print_mutex);
        s_gfx_dev.print_mutex = RT_NULL;
    }
    if (s_gfx_dev.ctx_mutex != RT_NULL)
    {
        rt_mutex_delete(s_gfx_dev.ctx_mutex);
        s_gfx_dev.ctx_mutex = RT_NULL;
    }
    if (s_gfx_dev.mem_mutex != RT_NULL)
    {
        rt_mutex_delete(s_gfx_dev.mem_mutex);
        s_gfx_dev.mem_mutex = RT_NULL;
    }
    if (s_gfx_dev.gpu_mutex != RT_NULL)
    {
        rt_mutex_delete(s_gfx_dev.gpu_mutex);
        s_gfx_dev.gpu_mutex = RT_NULL;
    }
}

static int rt_hw_gfx_init(void)
{
    rt_err_t ret = RT_EOK;
    int lib_ret;
    rt_uint32_t chip_cfg;

    chip_cfg = *((volatile rt_uint32_t *)(rt_ubase_t)REG_SYS_CHIPCFG);
    if ((chip_cfg & SYS_CHIPCFG_MMDIS_BIT) != 0U)
    {
        LOG_W("MMDIS is set, GFX may not work properly!");
        return (int)(-RT_ERROR);
    }

    s_gfx_dev.gpu_mutex   = rt_mutex_create("gfx_gpu", RT_IPC_FLAG_PRIO);
    s_gfx_dev.mem_mutex   = rt_mutex_create("gfx_mem", RT_IPC_FLAG_PRIO);
    s_gfx_dev.ctx_mutex   = rt_mutex_create("gfx_ctx", RT_IPC_FLAG_PRIO);
    s_gfx_dev.print_mutex = rt_mutex_create("gfx_prt", RT_IPC_FLAG_PRIO);
    s_gfx_dev.idle_sem    = rt_sem_create("gfx_idle", 0, RT_IPC_FLAG_PRIO);

    if ((s_gfx_dev.gpu_mutex == RT_NULL) ||
        (s_gfx_dev.mem_mutex == RT_NULL) ||
        (s_gfx_dev.ctx_mutex == RT_NULL) ||
        (s_gfx_dev.print_mutex == RT_NULL) ||
        (s_gfx_dev.idle_sem == RT_NULL))
    {
        LOG_E("Failed to create GFX OSAL synchronization objects.");
        nu_gfx_cleanup_ipc();
        return (int)(-RT_ENOMEM);
    }

    (void)rt_sem_control(s_gfx_dev.idle_sem, RT_IPC_CMD_SET_VLIMIT, (void *)1);

    s_gfx_dev.pool_buf = rt_malloc_align(s_gfx_dev.pool_size, GFX_POOL_ALIGN);
    if ((s_gfx_dev.pool_buf == RT_NULL) && (s_gfx_dev.pool_size > GFX_POOL_MIN_SIZE))
    {
        s_gfx_dev.pool_size = GFX_POOL_MIN_SIZE;
        s_gfx_dev.pool_buf  = rt_malloc_align(s_gfx_dev.pool_size, GFX_POOL_ALIGN);
    }
    if (s_gfx_dev.pool_buf == RT_NULL)
    {
        LOG_E("Failed to allocate GFX pool (%u bytes).", s_gfx_dev.pool_size);
        nu_gfx_cleanup_ipc();
        return (int)(-RT_ENOMEM);
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE,
                         s_gfx_dev.pool_buf,
                         (int)s_gfx_dev.pool_size);
#endif

    CLK_SetModuleClock(GFX_MODULE, CLK_CLKSEL0_GFXSEL_EPLL, MODULE_NoMsk);
    CLK_EnableModuleClock(GFX_MODULE);
    nu_sys_ip_reset(s_gfx_dev.rst_idx);

    rt_hw_interrupt_mask(s_gfx_dev.irqn);
    rt_hw_interrupt_install(s_gfx_dev.irqn, nu_gfx_isr, &s_gfx_dev, NU_GFX_DEV_NAME);

    (void)gfx_osal_register_ops(&s_gfx_rtt_osal_ops);

    lib_ret = libgfx_init(s_gfx_dev.pool_buf, (unsigned int)s_gfx_dev.pool_size);
#if defined(USE_MA35_AARCH64)
    /* Restore system register unlock invariant after prebuilt libgfx_init */
    ma35_tzs_unlock();
#endif
    if (lib_ret != 0)
    {
        LOG_E("libgfx_init failed (%d).", lib_ret);
        (void)gfx_osal_register_ops(RT_NULL);
        CLK_DisableModuleClock(GFX_MODULE);
        rt_free_align(s_gfx_dev.pool_buf);
        s_gfx_dev.pool_buf = RT_NULL;
        nu_gfx_cleanup_ipc();
        return (int)(-RT_ERROR);
    }

    nu_gfx_read_hw_info(s_gfx_dev.reg_base, &s_gfx_dev.hw_info);

    /* Clear any pending interrupt latched during init before unmasking GIC */
    (void)nu_gfx_read_reg(s_gfx_dev.reg_base, GFX_REG_HI_INTR_ACK);
    s_gfx_dev.irq_count     = 0U;
    s_gfx_dev.last_intr_ack = 0U;
    (void)rt_sem_control(s_gfx_dev.idle_sem, RT_IPC_CMD_RESET, (void *)0);
    rt_hw_interrupt_umask(s_gfx_dev.irqn);

    s_gfx_dev.parent.type = RT_Device_Class_Miscellaneous;
#if defined(RT_USING_DEVICE_OPS)
    s_gfx_dev.parent.ops = &s_gfx_dev_ops;
#else
    s_gfx_dev.parent.init    = nu_gfx_dev_init;
    s_gfx_dev.parent.open    = nu_gfx_dev_open;
    s_gfx_dev.parent.close   = nu_gfx_dev_close;
    s_gfx_dev.parent.read    = RT_NULL;
    s_gfx_dev.parent.write   = RT_NULL;
    s_gfx_dev.parent.control = nu_gfx_dev_control;
#endif
    s_gfx_dev.parent.user_data = &s_gfx_dev;

    ret = rt_device_register(&s_gfx_dev.parent, NU_GFX_DEV_NAME, RT_DEVICE_FLAG_RDWR);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to register '%s' device (%d).", NU_GFX_DEV_NAME, (int)ret);
        rt_hw_interrupt_mask(s_gfx_dev.irqn);
        (void)libgfx_deinit();
        (void)gfx_osal_register_ops(RT_NULL);
        CLK_DisableModuleClock(GFX_MODULE);
        rt_free_align(s_gfx_dev.pool_buf);
        s_gfx_dev.pool_buf = RT_NULL;
        nu_gfx_cleanup_ipc();
        return (int)ret;
    }

    s_gfx_dev.initialized = RT_TRUE;
    LOG_I("GFX GC520L (model 0x%04x rev 0x%04x) pool@%p, length: %u",
          s_gfx_dev.hw_info.chip_model,
          s_gfx_dev.hw_info.chip_rev,
          s_gfx_dev.pool_buf,
          s_gfx_dev.pool_size);

    return (int)RT_EOK;
}
INIT_DEVICE_EXPORT(rt_hw_gfx_init);

#endif /* defined(BSP_USING_GFX) */
