/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_HWSEM)

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_hwsem.h"
#include "drv_sys.h"
#include "nu_bitutil.h"
#include <rthw.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.hwsem"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

enum
{
    HWSEM_START = -1,
#if defined(BSP_USING_HWSEM0)
    HWSEM0_IDX,
#endif
    HWSEM_END
};

/* Types / Structures ---------------------------------------------------------*/
struct nu_mutex_priv
{
    struct nu_mutex parent;

    rt_thread_t owner;
    uint8_t key;
    uint8_t locked_key;
    uint8_t hold;
    struct rt_completion completion;
    void *user_data;
};
typedef struct nu_mutex_priv *nu_mutex_priv_t;

struct nu_hwsem
{
    struct rt_device  dev;
    char            *name;
    HWSEM_T         *base;
    IRQn_Type       irqn;
    uint32_t        rstidx;

    struct nu_mutex_priv mutex[evHWSEM_CNT];
};
typedef struct nu_hwsem *nu_hwsem_t;

/* Static Function Prototypes ------------------------------------------------*/
static void nu_hwsem_isr(int vector, void *param);
static rt_err_t hwsem_register(struct rt_device *device, const char *name, void *user_data);

/* Static Variables ----------------------------------------------------------*/
static struct rt_spinlock s_hwsem_lock;

static struct nu_hwsem nu_hwsem_arr [] =
{
#if defined(BSP_USING_HWSEM0)
    {
        .name   = "hwsem0",
        .base   = HWSEM0,
        .irqn   = HWSEM0_IRQn,
        .rstidx = HWSEM0_RST,
    },
#endif
}; /* nu_hwsem */

/* Functions Implementation --------------------------------------------------*/
/**
 * All HWSEM interrupt service routine
 */
static void nu_hwsem_isr(int vector, void *param)
{
    nu_hwsem_t psNuHwSem = (nu_hwsem_t)param;
    rt_int32_t irqidx;

    RT_UNUSED(vector);

    volatile uint32_t vu32Intsts = psNuHwSem->base->INTSTS_CORE;

    while ((irqidx = nu_ctz(vu32Intsts)) < evHWSEM_CNT)
    {
        nu_mutex_priv_t priv = (nu_mutex_priv_t)&psNuHwSem->mutex[irqidx];
        uint32_t u32IsrBitMask = 1U << irqidx;

        HWSEM_CLR_INT_FLAG(psNuHwSem->base, irqidx);

        /* Unlocked, Signal waiter. */
        rt_completion_done(&priv->completion);

        /* Clear sent bit */
        vu32Intsts &= ~(u32IsrBitMask);
    }
}

nu_mutex_t nu_mutex_init(struct rt_device *device, E_HWSEM_ID id)
{
    RT_ASSERT(device != RT_NULL);

    if (id < evHWSEM_CNT)
    {
        nu_hwsem_t psNuHwSem = (nu_hwsem_t)device->user_data;
        nu_mutex_t mutex = (nu_mutex_t)&psNuHwSem->mutex[id];
        nu_mutex_priv_t priv = (nu_mutex_priv_t)mutex;
        rt_base_t level;

        level = rt_spin_lock_irqsave(&s_hwsem_lock);
        if (priv->owner == RT_NULL)
        {
            priv->owner = rt_thread_self();
            priv->locked_key = 0;
            priv->hold = 0;
            rt_spin_unlock_irqrestore(&s_hwsem_lock, level);
            return mutex;
        }
        rt_spin_unlock_irqrestore(&s_hwsem_lock, level);
    }

    return RT_NULL;
}

void nu_mutex_deinit(struct rt_device *device, E_HWSEM_ID id)
{
    RT_ASSERT(device != RT_NULL);

    if (id < evHWSEM_CNT)
    {
        nu_hwsem_t psNuHwSem = (nu_hwsem_t)device->user_data;
        nu_mutex_t mutex = (nu_mutex_t)&psNuHwSem->mutex[id];
        nu_mutex_priv_t priv = (nu_mutex_priv_t)mutex;
        rt_base_t level;

        level = rt_spin_lock_irqsave(&s_hwsem_lock);
        if (priv->owner == rt_thread_self())
        {
            if ((priv->hold > 0) &&
                (HWSEM_IS_LOCKED(psNuHwSem->base, mutex->id) != 0) &&
                (HWSEM_GET_KEY(psNuHwSem->base, mutex->id) == priv->locked_key))
            {
                HWSEM_UNLOCK(psNuHwSem->base, mutex->id, priv->locked_key);
            }
            priv->hold = 0;
            priv->locked_key = 0;
            priv->owner = RT_NULL;
        }
        rt_spin_unlock_irqrestore(&s_hwsem_lock, level);
    }
}

rt_err_t nu_mutex_take(nu_mutex_t mutex, rt_int32_t timeout)
{
    rt_err_t ret = RT_EOK;
    nu_mutex_priv_t priv = (nu_mutex_priv_t)mutex;
    nu_hwsem_t dev;
    rt_base_t level;

    if (priv == RT_NULL)
    {
        return -RT_EINVAL;
    }

    dev = (nu_hwsem_t)priv->user_data;

    level = rt_spin_lock_irqsave(&s_hwsem_lock);
    if (priv->owner != rt_thread_self())
    {
        rt_spin_unlock_irqrestore(&s_hwsem_lock, level);
        return -RT_ERROR;
    }

    if ((priv->hold > 0) &&
        (HWSEM_IS_LOCKED(dev->base, mutex->id) != HWSEM_NOLOCK) &&
        (HWSEM_GET_KEY(dev->base, mutex->id) == priv->locked_key))
    {
        priv->hold++;
        rt_spin_unlock_irqrestore(&s_hwsem_lock, level);
        return RT_EOK;
    }
    rt_spin_unlock_irqrestore(&s_hwsem_lock, level);

    while (1)
    {
        uint8_t u8PrivKey;

        level = rt_spin_lock_irqsave(&s_hwsem_lock);
        u8PrivKey = priv->key;
#ifdef RT_USING_SMP
        u8PrivKey |= (uint8_t)(rt_hw_cpu_id() << 6);
#endif /* RT_USING_SMP */

        if (HWSEM_IS_LOCKED(dev->base, mutex->id) == HWSEM_NOLOCK)
        {
            HWSEM_LOCK(dev->base, mutex->id, u8PrivKey);
            if (HWSEM_GET_KEY(dev->base, mutex->id) == u8PrivKey)
            {
                priv->locked_key = u8PrivKey;
                priv->hold = 1;
                HWSEM_DISABLE_INT(dev->base, mutex->id);
                rt_spin_unlock_irqrestore(&s_hwsem_lock, level);
                break;
            }
        }

        HWSEM_ENABLE_INT(dev->base, mutex->id);
        rt_spin_unlock_irqrestore(&s_hwsem_lock, level);

        if (rt_completion_wait(&priv->completion, timeout) != RT_EOK)
        {
            level = rt_spin_lock_irqsave(&s_hwsem_lock);
            HWSEM_DISABLE_INT(dev->base, mutex->id);
            rt_spin_unlock_irqrestore(&s_hwsem_lock, level);
            ret = -RT_EBUSY;
            break;
        }
    }

    return ret;
}
RTM_EXPORT(nu_mutex_take);

rt_err_t nu_mutex_release(nu_mutex_t mutex)
{
    rt_err_t ret = RT_EOK;
    nu_mutex_priv_t priv = (nu_mutex_priv_t)mutex;
    nu_hwsem_t dev;
    rt_base_t level;

    if (priv == RT_NULL)
    {
        return -RT_EINVAL;
    }

    dev = (nu_hwsem_t)priv->user_data;

    level = rt_spin_lock_irqsave(&s_hwsem_lock);
    if (priv->owner != rt_thread_self())
    {
        rt_spin_unlock_irqrestore(&s_hwsem_lock, level);
        return -RT_ERROR;
    }

    if ((priv->hold > 0) &&
        (HWSEM_IS_LOCKED(dev->base, mutex->id) != 0) &&
        (HWSEM_GET_KEY(dev->base, mutex->id) == priv->locked_key))
    {
        priv->hold--;
        if (priv->hold == 0)
        {
            HWSEM_UNLOCK(dev->base, mutex->id, priv->locked_key);
            priv->locked_key = 0;
        }
    }
    else
    {
        ret = -RT_ERROR;
    }
    rt_spin_unlock_irqrestore(&s_hwsem_lock, level);

    return ret;
}
RTM_EXPORT(nu_mutex_release);

static rt_err_t hwsem_register(struct rt_device *device, const char *name, void *user_data)
{
    RT_ASSERT(device);

    device->type        = RT_Device_Class_Miscellaneous;
    device->rx_indicate = RT_NULL;
    device->tx_complete = RT_NULL;

#ifdef RT_USING_DEVICE_OPS
    device->ops         = RT_NULL;
#else
    device->init        = RT_NULL;
    device->open        = RT_NULL;
    device->close       = RT_NULL;
    device->read        = RT_NULL;
    device->write       = RT_NULL;
    device->control     = RT_NULL;
#endif
    device->user_data   = user_data;

    return rt_device_register(device, name, RT_DEVICE_FLAG_RDONLY | RT_DEVICE_FLAG_STANDALONE);
}

/**
 * Hardware Sem Initialization
 */
int rt_hw_hwsem_init(void)
{
    int i, j;
    rt_err_t ret = RT_EOK;

    rt_spin_lock_init(&s_hwsem_lock);

    for (i = (HWSEM_START + 1); i < HWSEM_END; i++)
    {
#if !defined(USE_MA35_RTP)
        /* Reset this module */
        nu_sys_ip_reset(nu_hwsem_arr[i].rstidx);
#endif
        for (j = 0; j < evHWSEM_CNT; j++)
        {
            nu_hwsem_arr[i].mutex[j].parent.id = (E_HWSEM_ID)j;
            nu_hwsem_arr[i].mutex[j].user_data = (void *)&nu_hwsem_arr[i];
            nu_hwsem_arr[i].mutex[j].key = (HWSEM_LOCK_BY_OWNER << 4) | j;   // CoreID + SemID
            nu_hwsem_arr[i].mutex[j].locked_key = 0;
            nu_hwsem_arr[i].mutex[j].hold = 0;
            nu_hwsem_arr[i].mutex[j].owner = RT_NULL;
            rt_completion_init(&nu_hwsem_arr[i].mutex[j].completion);

            if (HWSEM_IS_LOCKED(nu_hwsem_arr[i].base, j) == HWSEM_LOCK_BY_OWNER)
                HWSEM_UNLOCK(nu_hwsem_arr[i].base, j, nu_hwsem_arr[i].mutex[j].key);

            /* Disable interrupt */
            HWSEM_DISABLE_INT(nu_hwsem_arr[i].base, j);
        }

        rt_hw_interrupt_install(nu_hwsem_arr[i].irqn, nu_hwsem_isr, &nu_hwsem_arr[i], nu_hwsem_arr[i].name);
        rt_hw_interrupt_umask(nu_hwsem_arr[i].irqn);

        ret = hwsem_register(&nu_hwsem_arr[i].dev, (const char *)nu_hwsem_arr[i].name, (void *)&nu_hwsem_arr[i]);
        RT_ASSERT(ret == RT_EOK);
    }

    return 0;
}
INIT_BOARD_EXPORT(rt_hw_hwsem_init);

#endif /* defined(BSP_USING_HWSEM) */
