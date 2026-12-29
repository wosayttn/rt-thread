/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(BSP_USING_HWSEM)

#include <rtthread.h>
#include <stdint.h>
#include "drv_common.h"
#include "drv_hwsem.h"

#define DEF_COUNTER_ADDR_RTP    (0x300000UL)
#define DEF_COUNTER_ADDR_A35    ((0x80000000UL + DEF_COUNTER_ADDR_RTP) | UNCACHEABLE)

#if defined(USE_MA35_RTP)
#define DEF_COUNTER_ADDR        DEF_COUNTER_ADDR_RTP
#else
#define DEF_COUNTER_ADDR        DEF_COUNTER_ADDR_A35
#endif

static void hwsem_counter_go(void *parameter)
{
    rt_err_t ret;
    rt_device_t psNuHwSem  = (rt_device_t)parameter;
    volatile uint32_t *pu32Counter = (volatile uint32_t *)(uintptr_t)DEF_COUNTER_ADDR;
    nu_mutex_t psNuMutex;

    psNuMutex = nu_mutex_init(psNuHwSem, evHWSEM0);
    if (psNuMutex == RT_NULL)
    {
        return;
    }

    *pu32Counter = 0U;
    while (1)
    {
        ret = nu_mutex_take(psNuMutex, RT_WAITING_FOREVER);
        if (ret != RT_EOK)
        {
            continue;
        }

        if (*pu32Counter >= 10U)
        {
            nu_mutex_release(psNuMutex);
            break;
        }
        else
        {
            *pu32Counter = *pu32Counter + 1U;
        }

#ifdef RT_USING_SMP
        rt_kprintf("[%p@CPU-%d] -> Inc %u@0x%lx\n",
                   rt_thread_self(),
                   rt_hw_cpu_id(),
                   (unsigned int)*pu32Counter,
                   (unsigned long)DEF_COUNTER_ADDR);
#else
        rt_kprintf("[%p] -> Inc %u@0x%lx\n",
                   rt_thread_self(),
                   (unsigned int)*pu32Counter,
                   (unsigned long)DEF_COUNTER_ADDR);
#endif /* RT_USING_SMP */

        nu_mutex_release(psNuMutex);
        rt_thread_mdelay(500);
    }

    nu_mutex_deinit(psNuHwSem, evHWSEM0);
}

static int hwsem_counter_app(void)
{
    rt_err_t result;
    rt_thread_t thread;
    rt_device_t psNuHwSem = rt_device_find("hwsem0");

    if (psNuHwSem == RT_NULL)
    {
        return -1;
    }

    thread = rt_thread_create("hwsa35", hwsem_counter_go, (void *)psNuHwSem, 2048, 25, 20);
    if (thread != RT_NULL)
    {
#ifdef RT_USING_SMP
        (void)rt_thread_control(thread, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)0);
#endif
        result = rt_thread_startup(thread);
        RT_ASSERT(result == RT_EOK);
    }

    return 0;
}
MSH_CMD_EXPORT_ALIAS(hwsem_counter_app, nu_hwsem_counter_app, demo hwsem);

#endif /* defined(BSP_USING_HWSEM) */

