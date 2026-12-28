/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_VDE)

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_sys.h"
#include "vde_lib.h"
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.vde"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define VDE_DEV_NAME            "vde"
#ifndef BSP_VDE_DMA_POOL_SIZE
#define BSP_VDE_DMA_POOL_SIZE   0x06000000U
#endif
#define VDE_DMA_POOL_MIN_SIZE   0x04000000U
#define VDE_DMA_POOL_ALIGN      4096U
#define REG_SYS_CHIPCFG         (SYS_BASE + 0x1F4UL)
#define SYS_CHIPCFG_MMDIS_MSK   (1U << 7)

/* Types / Structures ---------------------------------------------------------*/
struct nu_vde_dev
{
    struct rt_device parent;
    rt_ubase_t       reg_base;
    IRQn_Type        irqn;
    rt_uint32_t      rst_idx;
    void            *dma_buf;
    rt_uint32_t      dma_size;
    rt_bool_t        initialized;
};

/* Static Function Prototypes ------------------------------------------------*/
static void *nu_vde_osal_mutex_create(void);
static void nu_vde_osal_mutex_delete(void *mutex);
static int nu_vde_osal_mutex_lock(void *mutex, uint32_t timeout_ms);
static void nu_vde_osal_mutex_unlock(void *mutex);

static void *nu_vde_osal_event_create(void);
static void nu_vde_osal_event_delete(void *event);
static void nu_vde_osal_event_reset(void *event);
static int nu_vde_osal_event_wait(void *event, uint32_t timeout_ms);
static void nu_vde_osal_event_signal(void *event);

static uint32_t nu_vde_osal_get_tick_ms(void);
static void nu_vde_osal_udelay(uint32_t us);
static void nu_vde_osal_log(const char *msg);

static void nu_vde_osal_dcache_clean(void *addr, size_t size);
static void nu_vde_osal_dcache_invalidate(void *addr, size_t size);
static void nu_vde_osal_dcache_clean_invalidate(void *addr, size_t size);
static uintptr_t nu_vde_osal_va_to_pa(const void *vaddr);
static void *nu_vde_osal_pa_to_va(uintptr_t paddr);

static void nu_vde_osal_irq_enable(void);
static void nu_vde_osal_irq_disable(void);

static void nu_vde_isr(int vector, void *param);
static rt_err_t nu_vde_dev_init(rt_device_t dev);
static rt_err_t nu_vde_dev_open(rt_device_t dev, rt_uint16_t oflag);
static rt_err_t nu_vde_dev_close(rt_device_t dev);
static rt_err_t nu_vde_dev_control(rt_device_t dev, int cmd, void *args);

/* Static Variables ----------------------------------------------------------*/
static struct nu_vde_dev s_vde_dev =
{
    .reg_base    = (rt_ubase_t)VDEC_BASE,
    .irqn        = VDE_IRQn,
    .rst_idx     = VDEC_RST,
    .dma_buf     = RT_NULL,
    .dma_size    = BSP_VDE_DMA_POOL_SIZE,
    .initialized = RT_FALSE,
};

static const struct vde_osal_ops s_vde_osal_ops =
{
    .mutex_create            = nu_vde_osal_mutex_create,
    .mutex_delete            = nu_vde_osal_mutex_delete,
    .mutex_lock              = nu_vde_osal_mutex_lock,
    .mutex_unlock            = nu_vde_osal_mutex_unlock,
    .event_create            = nu_vde_osal_event_create,
    .event_delete            = nu_vde_osal_event_delete,
    .event_reset             = nu_vde_osal_event_reset,
    .event_wait              = nu_vde_osal_event_wait,
    .event_signal            = nu_vde_osal_event_signal,
    .get_tick_ms             = nu_vde_osal_get_tick_ms,
    .udelay                  = nu_vde_osal_udelay,
    .log                     = nu_vde_osal_log,
    .dcache_clean            = nu_vde_osal_dcache_clean,
    .dcache_invalidate       = nu_vde_osal_dcache_invalidate,
    .dcache_clean_invalidate = nu_vde_osal_dcache_clean_invalidate,
    .va_to_pa                = nu_vde_osal_va_to_pa,
    .pa_to_va                = nu_vde_osal_pa_to_va,
    .irq_enable              = nu_vde_osal_irq_enable,
    .irq_disable             = nu_vde_osal_irq_disable,
};

#if defined(RT_USING_DEVICE_OPS)
static const struct rt_device_ops s_vde_dev_ops =
{
    .init    = nu_vde_dev_init,
    .open    = nu_vde_dev_open,
    .close   = nu_vde_dev_close,
    .read    = RT_NULL,
    .write   = RT_NULL,
    .control = nu_vde_dev_control,
};
#endif

/* Functions Implementation --------------------------------------------------*/
static void *nu_vde_osal_mutex_create(void)
{
    return (void *)rt_mutex_create("vde_mtx", RT_IPC_FLAG_PRIO);
}

static void nu_vde_osal_mutex_delete(void *mutex)
{
    if (mutex != RT_NULL)
    {
        rt_mutex_delete((rt_mutex_t)mutex);
    }
}

static int nu_vde_osal_mutex_lock(void *mutex, uint32_t timeout_ms)
{
    rt_int32_t ticks;

    if (mutex == RT_NULL)
    {
        return -1;
    }

    if (timeout_ms == VDE_WAIT_FOREVER)
    {
        ticks = RT_WAITING_FOREVER;
    }
    else
    {
        ticks = (rt_int32_t)rt_tick_from_millisecond((rt_int32_t)timeout_ms);
        if (ticks <= 0 && timeout_ms > 0U)
        {
            ticks = 1;
        }
    }

    return (rt_mutex_take((rt_mutex_t)mutex, ticks) == RT_EOK) ? 0 : -1;
}

static void nu_vde_osal_mutex_unlock(void *mutex)
{
    if (mutex != RT_NULL)
    {
        rt_mutex_release((rt_mutex_t)mutex);
    }
}

static void *nu_vde_osal_event_create(void)
{
    struct rt_completion *comp;

    comp = (struct rt_completion *)rt_malloc(sizeof(struct rt_completion));
    if (comp != RT_NULL)
    {
        rt_completion_init(comp);
    }

    return (void *)comp;
}

static void nu_vde_osal_event_delete(void *event)
{
    if (event != RT_NULL)
    {
        rt_free(event);
    }
}

static void nu_vde_osal_event_reset(void *event)
{
    if (event != RT_NULL)
    {
        rt_completion_init((struct rt_completion *)event);
    }
}

static int nu_vde_osal_event_wait(void *event, uint32_t timeout_ms)
{
    rt_int32_t ticks;

    if (event == RT_NULL)
    {
        return -1;
    }

    if (timeout_ms == VDE_WAIT_FOREVER)
    {
        ticks = RT_WAITING_FOREVER;
    }
    else
    {
        ticks = (rt_int32_t)rt_tick_from_millisecond((rt_int32_t)timeout_ms);
        if (ticks <= 0 && timeout_ms > 0U)
        {
            ticks = 1;
        }
    }

    return (rt_completion_wait((struct rt_completion *)event, ticks) == RT_EOK) ? 0 : -1;
}

static void nu_vde_osal_event_signal(void *event)
{
    if (event != RT_NULL)
    {
        rt_completion_done((struct rt_completion *)event);
    }
}

static uint32_t nu_vde_osal_get_tick_ms(void)
{
    return (uint32_t)(((rt_uint64_t)rt_tick_get() * 1000ULL) / (rt_uint64_t)RT_TICK_PER_SECOND);
}

static void nu_vde_osal_udelay(uint32_t us)
{
    rt_hw_us_delay((rt_uint32_t)us);
}

static void nu_vde_osal_log(const char *msg)
{
    if (msg != RT_NULL)
    {
        LOG_I("%s", msg);
    }
}

static void nu_vde_osal_dcache_clean(void *addr, size_t size)
{
#if defined(RT_USING_CACHE)
    if (addr != RT_NULL && size > 0U)
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, addr, (int)size);
    }
#else
    RT_UNUSED(addr);
    RT_UNUSED(size);
#endif
}

static void nu_vde_osal_dcache_invalidate(void *addr, size_t size)
{
#if defined(RT_USING_CACHE)
    if (addr != RT_NULL && size > 0U)
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, addr, (int)size);
    }
#else
    RT_UNUSED(addr);
    RT_UNUSED(size);
#endif
}

static void nu_vde_osal_dcache_clean_invalidate(void *addr, size_t size)
{
#if defined(RT_USING_CACHE)
    if (addr != RT_NULL && size > 0U)
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, addr, (int)size);
    }
#else
    RT_UNUSED(addr);
    RT_UNUSED(size);
#endif
}

static uintptr_t nu_vde_osal_va_to_pa(const void *vaddr)
{
    return (uintptr_t)VA2PA(vaddr);
}

static void *nu_vde_osal_pa_to_va(uintptr_t paddr)
{
    return (void *)PA2VA(paddr);
}

static void nu_vde_osal_irq_enable(void)
{
    rt_hw_interrupt_umask(s_vde_dev.irqn);
}

static void nu_vde_osal_irq_disable(void)
{
    rt_hw_interrupt_mask(s_vde_dev.irqn);
}

static void nu_vde_isr(int vector, void *param)
{
    RT_UNUSED(vector);
    RT_UNUSED(param);

    (void)vde_irq_handler();
}

static rt_err_t nu_vde_dev_init(rt_device_t dev)
{
    RT_ASSERT(dev != RT_NULL);
    return RT_EOK;
}

static rt_err_t nu_vde_dev_open(rt_device_t dev, rt_uint16_t oflag)
{
    struct nu_vde_dev *vde_dev = (struct nu_vde_dev *)dev;

    RT_ASSERT(vde_dev != RT_NULL);
    RT_UNUSED(oflag);

    if (!vde_dev->initialized)
    {
        return -RT_ERROR;
    }

    return RT_EOK;
}

static rt_err_t nu_vde_dev_close(rt_device_t dev)
{
    RT_ASSERT(dev != RT_NULL);
    return RT_EOK;
}

static rt_err_t nu_vde_dev_control(rt_device_t dev, int cmd, void *args)
{
    RT_ASSERT(dev != RT_NULL);
    RT_UNUSED(cmd);
    RT_UNUSED(args);

    return -RT_ENOSYS;
}

static int rt_hw_vde_init(void)
{
    rt_err_t ret = RT_EOK;
    int lib_ret;
    rt_uint32_t chip_cfg;
    struct vde_drv_cfg drv_cfg;

    chip_cfg = *((volatile rt_uint32_t *)(rt_ubase_t)REG_SYS_CHIPCFG);
    if ((chip_cfg & SYS_CHIPCFG_MMDIS_MSK) != 0U)
    {
        LOG_W("MMDIS is set, VDE may not work properly!");
        return (int)(-RT_ERROR);
    }

    s_vde_dev.dma_buf = rt_malloc_align(s_vde_dev.dma_size, VDE_DMA_POOL_ALIGN);
    if (s_vde_dev.dma_buf == RT_NULL && s_vde_dev.dma_size > VDE_DMA_POOL_MIN_SIZE)
    {
        s_vde_dev.dma_size = VDE_DMA_POOL_MIN_SIZE;
        s_vde_dev.dma_buf  = rt_malloc_align(s_vde_dev.dma_size, VDE_DMA_POOL_ALIGN);
    }
    if (s_vde_dev.dma_buf == RT_NULL)
    {
        LOG_E("Failed to allocate VDE DMA pool (%u bytes).", s_vde_dev.dma_size);
        return (int)(-RT_ENOMEM);
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE,
                         s_vde_dev.dma_buf,
                         (int)s_vde_dev.dma_size);
#endif

    nu_sys_ip_reset(s_vde_dev.rst_idx);

    rt_hw_interrupt_install(s_vde_dev.irqn, nu_vde_isr, &s_vde_dev, VDE_DEV_NAME);

    drv_cfg.reg_base = (uintptr_t)s_vde_dev.reg_base;
    drv_cfg.buf_base = (uint32_t)VA2PA(s_vde_dev.dma_buf);
    drv_cfg.buf_size = (uint32_t)s_vde_dev.dma_size;
    drv_cfg.osal     = &s_vde_osal_ops;

    lib_ret = vde_drv_init(&drv_cfg);
    if (lib_ret != VDE_OK)
    {
        LOG_E("vde_drv_init failed (%d).", lib_ret);
        rt_hw_interrupt_mask(s_vde_dev.irqn);
        rt_free_align(s_vde_dev.dma_buf);
        s_vde_dev.dma_buf = RT_NULL;
        return (int)(-RT_ERROR);
    }

    s_vde_dev.parent.type = RT_Device_Class_Miscellaneous;
#if defined(RT_USING_DEVICE_OPS)
    s_vde_dev.parent.ops = &s_vde_dev_ops;
#else
    s_vde_dev.parent.init    = nu_vde_dev_init;
    s_vde_dev.parent.open    = nu_vde_dev_open;
    s_vde_dev.parent.close   = nu_vde_dev_close;
    s_vde_dev.parent.read    = RT_NULL;
    s_vde_dev.parent.write   = RT_NULL;
    s_vde_dev.parent.control = nu_vde_dev_control;
#endif
    s_vde_dev.parent.user_data = &s_vde_dev;

    ret = rt_device_register(&s_vde_dev.parent, VDE_DEV_NAME, RT_DEVICE_FLAG_RDWR);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to register '%s' device (%d).", VDE_DEV_NAME, (int)ret);
        vde_drv_deinit();
        rt_free_align(s_vde_dev.dma_buf);
        s_vde_dev.dma_buf = RT_NULL;
        return (int)ret;
    }

    s_vde_dev.initialized = RT_TRUE;
    LOG_I("VDE working buffer@%p, length: %u", s_vde_dev.dma_buf, s_vde_dev.dma_size);

    return (int)RT_EOK;
}
INIT_DEVICE_EXPORT(rt_hw_vde_init);

#endif /* defined(BSP_USING_VDE) */
