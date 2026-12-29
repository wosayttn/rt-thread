/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(RT_USING_SMP)

#include <rtthread.h>
#include <rthw.h>
#include <stdint.h>
#include "drv_common.h"

#define DEF_COUNTER_ADDR_RTP    (3UL * 1024UL * 1024UL)
#define DEF_COUNTER_ADDR_A35    ((0x80000000UL + DEF_COUNTER_ADDR_RTP) | UNCACHEABLE)

#if defined(USE_MA35_RTP)
#define DEF_COUNTER_ADDR        DEF_COUNTER_ADDR_RTP
#else
#define DEF_COUNTER_ADDR        DEF_COUNTER_ADDR_A35
#endif

#define SMP_MEMCPY_BUF_SIZE     (4096U)
#define SMP_MEMCPY_TIMES        (500000UL)

typedef struct
{
    rt_mutex_t mutex;
    rt_sem_t   done_sem;
} happy_mutex_ctx_t;

static volatile rt_bool_t s_counter_running   = RT_FALSE;
static volatile rt_bool_t s_counter_stop_req  = RT_FALSE;
static rt_sem_t           s_counter_done_sem  = RT_NULL;
static volatile rt_bool_t s_happy_mutex_busy  = RT_FALSE;

void happy_counter(void *pdata)
{
    uint32_t counter = 0U;

    RT_UNUSED(pdata);

    while (!s_counter_stop_req)
    {
        uint32_t step;

        rt_kprintf("cpu-%d %u\r\n", rt_hw_cpu_id(), (unsigned int)counter++);
        for (step = 0U; (step < 10U) && !s_counter_stop_req; step++)
        {
            rt_thread_mdelay(100);
        }
    }

    {
        rt_base_t level = rt_hw_interrupt_disable();
        s_counter_running  = RT_FALSE;
        s_counter_stop_req = RT_FALSE;
        rt_hw_interrupt_enable(level);
    }

    if (s_counter_done_sem != RT_NULL)
    {
        (void)rt_sem_release(s_counter_done_sem);
    }
}

void go_happy_counter(void)
{
    rt_base_t level;
    rt_thread_t tid;

    level = rt_hw_interrupt_disable();
    if (s_counter_running)
    {
        rt_hw_interrupt_enable(level);
        rt_kprintf("happy_counter is already running; use 'stop_happy_counter' first\n");
        return;
    }
    s_counter_running  = RT_TRUE;
    s_counter_stop_req = RT_FALSE;
    rt_hw_interrupt_enable(level);

    if (s_counter_done_sem == RT_NULL)
    {
        s_counter_done_sem = rt_sem_create("hcnt_d", 0, RT_IPC_FLAG_FIFO);
        if (s_counter_done_sem == RT_NULL)
        {
            level = rt_hw_interrupt_disable();
            s_counter_running = RT_FALSE;
            rt_hw_interrupt_enable(level);
            rt_kprintf("create counter completion sem failed\n");
            return;
        }
    }
    else
    {
        while (rt_sem_trytake(s_counter_done_sem) == RT_EOK)
        {
        }
    }

    tid = rt_thread_create("cpu-1", happy_counter, RT_NULL, 2048, 10, 20);
    if (tid == RT_NULL)
    {
        level = rt_hw_interrupt_disable();
        s_counter_running = RT_FALSE;
        rt_hw_interrupt_enable(level);
        rt_kprintf("create happy_counter thread failed\n");
        return;
    }

    (void)rt_thread_control(tid, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)1);
    (void)rt_thread_startup(tid);
}
MSH_CMD_EXPORT_ALIAS(go_happy_counter, nu_go_happy_counter, go happy counter);

void stop_happy_counter(void)
{
    rt_base_t level;

    level = rt_hw_interrupt_disable();
    if (!s_counter_running)
    {
        rt_hw_interrupt_enable(level);
        rt_kprintf("happy_counter is not running\n");
        return;
    }
    s_counter_stop_req = RT_TRUE;
    rt_hw_interrupt_enable(level);

    if (s_counter_done_sem != RT_NULL)
    {
        (void)rt_sem_take(s_counter_done_sem, rt_tick_from_millisecond(2000));
    }

    rt_kprintf("happy_counter stopped\n");
}
MSH_CMD_EXPORT_ALIAS(stop_happy_counter, nu_stop_happy_counter, stop happy counter);

void happy_memcpy(void *pdata)
{
    volatile uint32_t counter = 0U;
    void *srcbuf;
    void *dstbuf;
    rt_tick_t last;
    rt_tick_t now;
    rt_size_t align = (rt_size_t)nu_cpu_dcache_line_size();

    RT_UNUSED(pdata);

    if (align < sizeof(void *))
    {
        align = sizeof(void *);
    }

    srcbuf = rt_malloc_align(SMP_MEMCPY_BUF_SIZE, align);
    dstbuf = rt_malloc_align(SMP_MEMCPY_BUF_SIZE, align);
    if ((srcbuf == RT_NULL) || (dstbuf == RT_NULL))
    {
        if (srcbuf != RT_NULL)
        {
            rt_free_align(srcbuf);
        }
        if (dstbuf != RT_NULL)
        {
            rt_free_align(dstbuf);
        }
        return;
    }

    now = rt_tick_get();
    while (counter < SMP_MEMCPY_TIMES)
    {
        rt_memcpy(dstbuf, srcbuf, SMP_MEMCPY_BUF_SIZE);
        counter++;
    }
    last = rt_tick_get();

    if (rt_hw_cpu_id() == 1)
    {
        rt_thread_mdelay(1000);
    }

    rt_kprintf("%lu Bytes copied by cpu-%d in %lu ms\n",
               (unsigned long)(SMP_MEMCPY_TIMES * SMP_MEMCPY_BUF_SIZE),
               rt_hw_cpu_id(),
               (unsigned long)(last - now));

    rt_free_align(srcbuf);
    rt_free_align(dstbuf);
}

void go_happy_memcpy_0_1(void)
{
    rt_thread_t tid0;
    rt_thread_t tid1;

    tid0 = rt_thread_create("cpu-0", happy_memcpy, RT_NULL, 2048, 10, 20);
    tid1 = rt_thread_create("cpu-1", happy_memcpy, RT_NULL, 2048, 10, 20);

    if (tid0 != RT_NULL)
    {
        (void)rt_thread_control(tid0, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)0);
        (void)rt_thread_startup(tid0);
    }
    if (tid1 != RT_NULL)
    {
        (void)rt_thread_control(tid1, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)1);
        (void)rt_thread_startup(tid1);
    }
}
MSH_CMD_EXPORT_ALIAS(go_happy_memcpy_0_1, nu_go_happy_memcpy_0_1, go happy memcpy on dual-core);

void go_happy_memcpy_0(void)
{
    rt_thread_t tid0 = rt_thread_create("cpu-0", happy_memcpy, RT_NULL, 2048, 10, 20);

    if (tid0 != RT_NULL)
    {
        (void)rt_thread_control(tid0, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)0);
        (void)rt_thread_startup(tid0);
    }
}
MSH_CMD_EXPORT_ALIAS(go_happy_memcpy_0, nu_go_happy_memcpy_0, go happy memcpy on core0);

void go_happy_memcpy_1(void)
{
    rt_thread_t tid1 = rt_thread_create("cpu-1", happy_memcpy, RT_NULL, 2048, 10, 20);

    if (tid1 != RT_NULL)
    {
        (void)rt_thread_control(tid1, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)1);
        (void)rt_thread_startup(tid1);
    }
}
MSH_CMD_EXPORT_ALIAS(go_happy_memcpy_1, nu_go_happy_memcpy_1, go happy memcpy on core1);

static void happy_mutex(void *parameter)
{
    rt_err_t ret;
    happy_mutex_ctx_t *ctx = (happy_mutex_ctx_t *)parameter;
    volatile uint32_t *pu32Counter = (volatile uint32_t *)(uintptr_t)DEF_COUNTER_ADDR;

    if ((ctx == RT_NULL) || (ctx->mutex == RT_NULL))
    {
        return;
    }

    while (1)
    {
        ret = rt_mutex_take(ctx->mutex, RT_WAITING_FOREVER);
        if (ret != RT_EOK)
        {
            continue;
        }

        if (*pu32Counter >= 1000U)
        {
            rt_mutex_release(ctx->mutex);
            break;
        }
        else
        {
            *pu32Counter = *pu32Counter + 1U;
        }

        rt_kprintf("[%p@CPU-%d] -> Inc %u@0x%lx\n",
                   rt_thread_self(),
                   rt_hw_cpu_id(),
                   (unsigned int)*pu32Counter,
                   (unsigned long)DEF_COUNTER_ADDR);

        rt_mutex_release(ctx->mutex);
    }

    if (ctx->done_sem != RT_NULL)
    {
        (void)rt_sem_release(ctx->done_sem);
    }
}

static int go_happy_mutex(void)
{
    happy_mutex_ctx_t ctx;
    volatile uint32_t *pu32Counter = (volatile uint32_t *)(uintptr_t)DEF_COUNTER_ADDR;
    rt_base_t level;
    rt_thread_t thread;
    uint32_t started = 0U;
    uint32_t i;

    level = rt_hw_interrupt_disable();
    if (s_happy_mutex_busy)
    {
        rt_hw_interrupt_enable(level);
        rt_kprintf("go_happy_mutex is already running\n");
        return -1;
    }
    s_happy_mutex_busy = RT_TRUE;
    rt_hw_interrupt_enable(level);

    ctx.mutex    = rt_mutex_create("mutexsem", RT_IPC_FLAG_PRIO);
    ctx.done_sem = rt_sem_create("mtxdone", 0, RT_IPC_FLAG_FIFO);
    if ((ctx.mutex == RT_NULL) || (ctx.done_sem == RT_NULL))
    {
        if (ctx.mutex != RT_NULL)
        {
            (void)rt_mutex_delete(ctx.mutex);
        }
        if (ctx.done_sem != RT_NULL)
        {
            (void)rt_sem_delete(ctx.done_sem);
        }
        level = rt_hw_interrupt_disable();
        s_happy_mutex_busy = RT_FALSE;
        rt_hw_interrupt_enable(level);
        rt_kprintf("create mutex/sem failed\n");
        return -1;
    }

    *pu32Counter = 0U;

    thread = rt_thread_create("mutex0", happy_mutex, (void *)&ctx, 2048, 25, 20);
    if (thread != RT_NULL)
    {
        (void)rt_thread_control(thread, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)0);
        if (rt_thread_startup(thread) == RT_EOK)
        {
            started++;
        }
    }

    thread = rt_thread_create("mutex1", happy_mutex, (void *)&ctx, 2048, 25, 20);
    if (thread != RT_NULL)
    {
        (void)rt_thread_control(thread, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)1);
        if (rt_thread_startup(thread) == RT_EOK)
        {
            started++;
        }
    }

    for (i = 0U; i < started; i++)
    {
        (void)rt_sem_take(ctx.done_sem, RT_WAITING_FOREVER);
    }

    (void)rt_sem_delete(ctx.done_sem);
    (void)rt_mutex_delete(ctx.mutex);

    level = rt_hw_interrupt_disable();
    s_happy_mutex_busy = RT_FALSE;
    rt_hw_interrupt_enable(level);

    return 0;
}
MSH_CMD_EXPORT_ALIAS(go_happy_mutex, nu_go_happy_mutex, demo mutex);

#endif /* defined(RT_USING_SMP) */
