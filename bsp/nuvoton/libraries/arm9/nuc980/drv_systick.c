/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.systick"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define USE_TIMER   5

/* Concatenate */
#define _CONCAT2_(x, y)       x##y
#define CONCAT2(x, y)         _CONCAT2_(x, y)

/* Concatenate the macros of timer instance for driver usage. */
#define SYSTICK               CONCAT2(TIMER, USE_TIMER)
#define SYSTICK_IRQ           CONCAT2(IRQ_TIMER, USE_TIMER)
#define SYSTICK_CKEN          CONCAT2(CONCAT2(TIMER, USE_TIMER), CKEN)
#define SYSTICK_RST           CONCAT2(CONCAT2(TIMER, USE_TIMER), RST)

static void nu_systick_isr(int vector, void *param)
{
    ETIMER_ClearIntFlag(USE_TIMER);
    rt_tick_increase();
}

void rt_hw_systick_init(void)
{
    nu_sys_ipclk_enable(SYSTICK_CKEN);

    nu_sys_ip_reset(SYSTICK_RST);

    /* Set timer frequency */
    ETIMER_Open(USE_TIMER, ETIMER_PERIODIC_MODE, RT_TICK_PER_SECOND);

    /* Enable timer interrupt */
    ETIMER_EnableInt(USE_TIMER);

    rt_hw_interrupt_install(SYSTICK_IRQ, nu_systick_isr, RT_NULL, "systick");
    rt_hw_interrupt_set_priority(SYSTICK_IRQ, IRQ_LEVEL_1);
    rt_hw_interrupt_umask(SYSTICK_IRQ);

    ETIMER_Start(USE_TIMER);
} /* rt_hw_systick_init */

void rt_hw_us_delay(rt_uint32_t us)
{
    rt_uint64_t ticks;
    rt_uint64_t tcnt = 0;
    rt_uint32_t told, tnow;
    rt_uint32_t cmp = ETIMER_GetCompareData(USE_TIMER);

    if (us == 0U || cmp == 0U)
    {
        return;
    }

    ticks = ((rt_uint64_t)us * (rt_uint64_t)cmp * (rt_uint64_t)RT_TICK_PER_SECOND) / 1000000ULL;
    if (ticks == 0ULL)
    {
        ticks = 1ULL;
    }

    told = ETIMER_GetCounter(USE_TIMER);
    while (tcnt < ticks)
    {
        /* Timer counter increments up to cmp. */
        tnow = ETIMER_GetCounter(USE_TIMER);
        if (tnow != told)
        {
            if (tnow > told)
            {
                tcnt += (tnow - told);
            }
            else
            {
                tcnt += (cmp - told) + tnow;
            }
            told = tnow;
        }
    }
} /* rt_hw_us_delay */

