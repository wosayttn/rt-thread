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
#define SMP_MUTEX_TARGET_COUNT  (10U)

typedef struct
{
    rt_mutex_t mutex;
    rt_sem_t   done_sem;
    uint32_t   cpu_inc[2];
} smp_mutex_ctx_t;

static volatile rt_bool_t s_counter_running   = RT_FALSE;
static volatile rt_bool_t s_counter_stop_req  = RT_FALSE;
static volatile uint32_t  s_counter_value     = 0U;
static rt_sem_t           s_counter_done_sem  = RT_NULL;
static volatile rt_bool_t s_mutex_test_busy   = RT_FALSE;

static void smp_counter_thread(void *pdata)
{
    uint32_t counter = 0U;

    RT_UNUSED(pdata);

    rt_kprintf("[smp_demo] counter thread started on CPU-%d\n", rt_hw_cpu_id());

    while (!s_counter_stop_req)
    {
        uint32_t step;

        s_counter_value = counter;
        rt_kprintf("[smp_demo] CPU-%d count=%u\n", rt_hw_cpu_id(), (unsigned int)counter++);
        for (step = 0U; (step < 10U) && !s_counter_stop_req; step++)
        {
            rt_thread_mdelay(100);
        }
    }

    rt_kprintf("[smp_demo] counter thread exiting on CPU-%d (last count=%u)\n",
               rt_hw_cpu_id(), (unsigned int)s_counter_value);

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

static void smp_counter_start(void)
{
    rt_base_t level;
    rt_thread_t tid;

    level = rt_hw_interrupt_disable();
    if (s_counter_running)
    {
        rt_hw_interrupt_enable(level);
        rt_kprintf("[smp_demo] counter is already running; use 'nu_smp_counter_stop' first\n");
        return;
    }
    s_counter_running  = RT_TRUE;
    s_counter_stop_req = RT_FALSE;
    s_counter_value    = 0U;
    rt_hw_interrupt_enable(level);

    if (s_counter_done_sem == RT_NULL)
    {
        s_counter_done_sem = rt_sem_create("scnt_d", 0, RT_IPC_FLAG_FIFO);
        if (s_counter_done_sem == RT_NULL)
        {
            level = rt_hw_interrupt_disable();
            s_counter_running = RT_FALSE;
            rt_hw_interrupt_enable(level);
            rt_kprintf("[smp_demo] create counter completion sem failed\n");
            return;
        }
    }
    else
    {
        while (rt_sem_trytake(s_counter_done_sem) == RT_EOK)
        {
        }
    }

    tid = rt_thread_create("smp_cnt1", smp_counter_thread, RT_NULL, 2048, 10, 20);
    if (tid == RT_NULL)
    {
        level = rt_hw_interrupt_disable();
        s_counter_running = RT_FALSE;
        rt_hw_interrupt_enable(level);
        rt_kprintf("[smp_demo] create counter thread failed\n");
        return;
    }

    rt_kprintf("[smp_demo] start counter bound to CPU-1 (1 Hz; run 'nu_smp_counter_stop' to stop)\n");
    (void)rt_thread_control(tid, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)1);
    (void)rt_thread_startup(tid);
}
MSH_CMD_EXPORT_ALIAS(smp_counter_start, nu_smp_counter_start, start 1 Hz counter thread on CPU-1);

static void smp_counter_stop(void)
{
    rt_base_t level;

    level = rt_hw_interrupt_disable();
    if (!s_counter_running)
    {
        rt_hw_interrupt_enable(level);
        rt_kprintf("[smp_demo] counter is not running\n");
        return;
    }
    s_counter_stop_req = RT_TRUE;
    rt_hw_interrupt_enable(level);

    rt_kprintf("[smp_demo] stopping counter...\n");
    if (s_counter_done_sem != RT_NULL)
    {
        (void)rt_sem_take(s_counter_done_sem, rt_tick_from_millisecond(2000));
    }

    rt_kprintf("[smp_demo] counter stopped (last count=%u)\n", (unsigned int)s_counter_value);
}
MSH_CMD_EXPORT_ALIAS(smp_counter_stop, nu_smp_counter_stop, stop CPU-1 counter thread);

static void smp_memcpy_thread(void *pdata)
{
    volatile uint32_t counter = 0U;
    void *srcbuf;
    void *dstbuf;
    rt_tick_t last;
    rt_tick_t now;
    uint64_t total_bytes = (uint64_t)SMP_MEMCPY_TIMES * (uint64_t)SMP_MEMCPY_BUF_SIZE;
    uint64_t elapsed_ms;
    uint64_t mbps_x10 = 0ULL;
    rt_size_t align = (rt_size_t)nu_cpu_dcache_line_size();
    int cpu_id = rt_hw_cpu_id();

    RT_UNUSED(pdata);

    if (align < sizeof(void *))
    {
        align = sizeof(void *);
    }

    srcbuf = rt_malloc_align(SMP_MEMCPY_BUF_SIZE, align);
    dstbuf = rt_malloc_align(SMP_MEMCPY_BUF_SIZE, align);
    if ((srcbuf == RT_NULL) || (dstbuf == RT_NULL))
    {
        rt_kprintf("[smp_demo] CPU-%d: malloc %u bytes failed\n", cpu_id, (unsigned int)SMP_MEMCPY_BUF_SIZE);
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

    rt_kprintf("[smp_demo] CPU-%d: memcpy running (%u B x %lu = %llu MB, src=%p, dst=%p, align=%u)\n",
               cpu_id,
               (unsigned int)SMP_MEMCPY_BUF_SIZE,
               (unsigned long)SMP_MEMCPY_TIMES,
               (unsigned long long)(total_bytes / (1024ULL * 1024ULL)),
               srcbuf,
               dstbuf,
               (unsigned int)align);

    now = rt_tick_get();
    while (counter < SMP_MEMCPY_TIMES)
    {
        rt_memcpy(dstbuf, srcbuf, SMP_MEMCPY_BUF_SIZE);
        counter++;
    }
    last = rt_tick_get();

    elapsed_ms = ((uint64_t)(last - now) * 1000ULL) / (uint64_t)RT_TICK_PER_SECOND;
    if (elapsed_ms > 0ULL)
    {
        mbps_x10 = (total_bytes * 10000ULL) / (elapsed_ms * 1024ULL * 1024ULL);
    }

    if (cpu_id == 1)
    {
        rt_thread_mdelay(1000);
    }

    rt_kprintf("[smp_demo] CPU-%d: done - %llu bytes copied in %llu ms (%llu.%llu MB/s)\n",
               cpu_id,
               (unsigned long long)total_bytes,
               (unsigned long long)elapsed_ms,
               (unsigned long long)(mbps_x10 / 10ULL),
               (unsigned long long)(mbps_x10 % 10ULL));

    rt_free_align(srcbuf);
    rt_free_align(dstbuf);
}

static void smp_memcpy_dual(void)
{
    rt_thread_t tid0;
    rt_thread_t tid1;

    rt_kprintf("[smp_demo] launch dual-core memcpy benchmark (CPU-0 & CPU-1, %u B x %lu per core)...\n",
               (unsigned int)SMP_MEMCPY_BUF_SIZE, (unsigned long)SMP_MEMCPY_TIMES);

    tid0 = rt_thread_create("smp_mc0", smp_memcpy_thread, RT_NULL, 2048, 10, 20);
    tid1 = rt_thread_create("smp_mc1", smp_memcpy_thread, RT_NULL, 2048, 10, 20);

    if (tid0 != RT_NULL)
    {
        (void)rt_thread_control(tid0, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)0);
        (void)rt_thread_startup(tid0);
    }
    else
    {
        rt_kprintf("[smp_demo] failed to create CPU-0 memcpy thread\n");
    }

    if (tid1 != RT_NULL)
    {
        (void)rt_thread_control(tid1, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)1);
        (void)rt_thread_startup(tid1);
    }
    else
    {
        rt_kprintf("[smp_demo] failed to create CPU-1 memcpy thread\n");
    }
}
MSH_CMD_EXPORT_ALIAS(smp_memcpy_dual, nu_smp_memcpy_dual, run memcpy benchmark on CPU-0 and CPU-1);

static void smp_memcpy_cpu0(void)
{
    rt_thread_t tid0 = rt_thread_create("smp_mc0", smp_memcpy_thread, RT_NULL, 2048, 10, 20);

    if (tid0 != RT_NULL)
    {
        rt_kprintf("[smp_demo] launch single-core memcpy benchmark on CPU-0 (%u B x %lu)...\n",
                   (unsigned int)SMP_MEMCPY_BUF_SIZE, (unsigned long)SMP_MEMCPY_TIMES);
        (void)rt_thread_control(tid0, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)0);
        (void)rt_thread_startup(tid0);
    }
    else
    {
        rt_kprintf("[smp_demo] failed to create CPU-0 memcpy thread\n");
    }
}
MSH_CMD_EXPORT_ALIAS(smp_memcpy_cpu0, nu_smp_memcpy_cpu0, run memcpy benchmark on CPU-0);

static void smp_memcpy_cpu1(void)
{
    rt_thread_t tid1 = rt_thread_create("smp_mc1", smp_memcpy_thread, RT_NULL, 2048, 10, 20);

    if (tid1 != RT_NULL)
    {
        rt_kprintf("[smp_demo] launch single-core memcpy benchmark on CPU-1 (%u B x %lu)...\n",
                   (unsigned int)SMP_MEMCPY_BUF_SIZE, (unsigned long)SMP_MEMCPY_TIMES);
        (void)rt_thread_control(tid1, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)1);
        (void)rt_thread_startup(tid1);
    }
    else
    {
        rt_kprintf("[smp_demo] failed to create CPU-1 memcpy thread\n");
    }
}
MSH_CMD_EXPORT_ALIAS(smp_memcpy_cpu1, nu_smp_memcpy_cpu1, run memcpy benchmark on CPU-1);

static void smp_mutex_thread(void *parameter)
{
    rt_err_t ret;
    smp_mutex_ctx_t *ctx = (smp_mutex_ctx_t *)parameter;
    volatile uint32_t *pu32Counter = (volatile uint32_t *)(uintptr_t)DEF_COUNTER_ADDR;

    if ((ctx == RT_NULL) || (ctx->mutex == RT_NULL))
    {
        return;
    }

    while (1)
    {
        int cpu_id;

        ret = rt_mutex_take(ctx->mutex, RT_WAITING_FOREVER);
        if (ret != RT_EOK)
        {
            continue;
        }

        if (*pu32Counter >= SMP_MUTEX_TARGET_COUNT)
        {
            rt_mutex_release(ctx->mutex);
            break;
        }
        else
        {
            *pu32Counter = *pu32Counter + 1U;
            cpu_id = rt_hw_cpu_id();
            if ((cpu_id >= 0) && (cpu_id < 2))
            {
                ctx->cpu_inc[cpu_id]++;
            }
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

static int smp_mutex_test(void)
{
    smp_mutex_ctx_t ctx;
    volatile uint32_t *pu32Counter = (volatile uint32_t *)(uintptr_t)DEF_COUNTER_ADDR;
    rt_base_t level;
    rt_thread_t thread;
    rt_tick_t t_start;
    uint64_t elapsed_ms;
    uint32_t final_cnt;
    uint32_t started = 0U;
    uint32_t i;

    level = rt_hw_interrupt_disable();
    if (s_mutex_test_busy)
    {
        rt_hw_interrupt_enable(level);
        rt_kprintf("[smp_demo] nu_smp_mutex_test is already running\n");
        return -1;
    }
    s_mutex_test_busy = RT_TRUE;
    rt_hw_interrupt_enable(level);

    ctx.cpu_inc[0] = 0U;
    ctx.cpu_inc[1] = 0U;
    ctx.mutex      = rt_mutex_create("smp_mtx", RT_IPC_FLAG_PRIO);
    ctx.done_sem   = rt_sem_create("mtxdone", 0, RT_IPC_FLAG_FIFO);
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
        s_mutex_test_busy = RT_FALSE;
        rt_hw_interrupt_enable(level);
        rt_kprintf("[smp_demo] create mutex/sem failed\n");
        return -1;
    }

    *pu32Counter = 0U;
    rt_kprintf("[smp_demo] start dual-core mutex test (CPU-0 & CPU-1, target=%u, shared=0x%lx)...\n",
               (unsigned int)SMP_MUTEX_TARGET_COUNT,
               (unsigned long)DEF_COUNTER_ADDR);
    t_start = rt_tick_get();

    thread = rt_thread_create("mutex0", smp_mutex_thread, (void *)&ctx, 2048, 25, 20);
    if (thread != RT_NULL)
    {
        (void)rt_thread_control(thread, RT_THREAD_CTRL_BIND_CPU, (void *)(uintptr_t)0);
        if (rt_thread_startup(thread) == RT_EOK)
        {
            started++;
        }
    }

    thread = rt_thread_create("mutex1", smp_mutex_thread, (void *)&ctx, 2048, 25, 20);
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

    elapsed_ms = ((uint64_t)(rt_tick_get() - t_start) * 1000ULL) / (uint64_t)RT_TICK_PER_SECOND;
    final_cnt  = *pu32Counter;

    (void)rt_sem_delete(ctx.done_sem);
    (void)rt_mutex_delete(ctx.mutex);

    level = rt_hw_interrupt_disable();
    s_mutex_test_busy = RT_FALSE;
    rt_hw_interrupt_enable(level);

    rt_kprintf("[smp_demo] mutex test %s: counter=%u/%u (CPU-0=%u, CPU-1=%u, sum=%u) in %llu ms\n",
               ((final_cnt == SMP_MUTEX_TARGET_COUNT) &&
                ((ctx.cpu_inc[0] + ctx.cpu_inc[1]) == SMP_MUTEX_TARGET_COUNT)) ? "PASS" : "FAIL",
               (unsigned int)final_cnt,
               (unsigned int)SMP_MUTEX_TARGET_COUNT,
               (unsigned int)ctx.cpu_inc[0],
               (unsigned int)ctx.cpu_inc[1],
               (unsigned int)(ctx.cpu_inc[0] + ctx.cpu_inc[1]),
               (unsigned long long)elapsed_ms);

    return 0;
}
MSH_CMD_EXPORT_ALIAS(smp_mutex_test, nu_smp_mutex_test, run dual-core mutex contention test);

#endif /* defined(RT_USING_SMP) */
