/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"
#include "nu_timer.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.timer"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define NU_TIMER_DEVICE(timer) (nu_timer_t)(timer)

enum
{
    TIMER_START = -1,
#if defined(BSP_USING_TIMER0)
    TIMER0_IDX,
#endif
#if defined(BSP_USING_TIMER1)
    TIMER1_IDX,
#endif
#if defined(BSP_USING_TIMER2)
    TIMER2_IDX,
#endif
#if defined(BSP_USING_TIMER3)
    TIMER3_IDX,
#endif
    /* BSP_USING_TIMER4 is reserved for Systick usage. */
    TIMER_CNT
};

/* Private typedef --------------------------------------------------------------*/
struct nu_timer
{
    rt_clock_timer_t  parent;
    struct rt_clock_timer_info info;
    char         *name;
    uint32_t      idx;
    IRQn_Type     irqn;
    E_SYS_IPRST   rstidx;
    E_SYS_IPCLK   clkidx;
};
typedef struct nu_timer *nu_timer_t;

/* Private functions ------------------------------------------------------------*/
static void nu_timer_init(rt_clock_timer_t *timer, rt_uint32_t state);
static rt_err_t nu_timer_start(rt_clock_timer_t *timer, rt_uint32_t cnt, rt_clock_timer_mode_t opmode);
static void nu_timer_stop(rt_clock_timer_t *timer);
static rt_uint32_t nu_timer_count_get(rt_clock_timer_t *timer);
static rt_err_t nu_timer_control(rt_clock_timer_t *timer, rt_uint32_t cmd, void *args);

/* Public functions -------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
static struct nu_timer nu_timer_arr [] =
{
#if defined(BSP_USING_TIMER0)
    {
        .name = "timer0",
        .idx  = 0,
        .irqn = IRQ_TMR0,
        .rstidx = TIMER0RST,
        .clkidx = TIMER0CKEN,
    },
#endif
#if defined(BSP_USING_TIMER1)
    {
        .name = "timer1",
        .idx  = 1,
        .irqn = IRQ_TMR1,
        .rstidx = TIMER1RST,
        .clkidx = TIMER1CKEN,
    },
#endif
#if defined(BSP_USING_TIMER2)
    {
        .name = "timer2",
        .idx  = 2,
        .irqn = IRQ_TMR2,
        .rstidx = TIMER2RST,
        .clkidx = TIMER2CKEN,
    },
#endif
#if defined(BSP_USING_TIMER3)
    {
        .name = "timer3",
        .idx  = 3,
        .irqn = IRQ_TMR3,
        .rstidx = TIMER3RST,
        .clkidx = TIMER3CKEN,
    },
#endif
    /* BSP_USING_TIMER4 is reserved for Systick usage. */
};

static const struct rt_clock_timer_ops nu_timer_ops =
{
    nu_timer_init,
    nu_timer_start,
    nu_timer_stop,
    nu_timer_count_get,
    nu_timer_control
};

/* Functions define ------------------------------------------------------------*/
static void nu_timer_init(rt_clock_timer_t *timer, rt_uint32_t state)
{
    nu_timer_t psNuTmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    if (1 == state)
    {
        uint32_t timer_clk;

        timer_clk = TIMER_GetModuleClock(psNuTmr->idx);
        psNuTmr->info.maxfreq = timer_clk;
        psNuTmr->info.minfreq = timer_clk / 256U;
        TIMER_Open(psNuTmr->idx, TIMER_ONESHOT_MODE, 1);
        TIMER_Stop(psNuTmr->idx);
        TIMER_EnableInt(psNuTmr->idx);
        rt_hw_interrupt_umask(psNuTmr->irqn);
    }
    else
    {
        rt_hw_interrupt_mask(psNuTmr->irqn);
        TIMER_DisableInt(psNuTmr->idx);
        TIMER_Close(psNuTmr->idx);
    }
}

static rt_err_t nu_timer_start(rt_clock_timer_t *timer, rt_uint32_t cnt, rt_clock_timer_mode_t opmode)
{
    rt_err_t ret = -RT_EINVAL;
    rt_uint32_t u32OpMode;

    nu_timer_t psNuTmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    if (cnt <= 1 || cnt > 0xFFFFFF)
    {
        goto exit_nu_timer_start;
    }

    switch (opmode)
    {
    case CLOCK_TIMER_MODE_PERIOD:
        u32OpMode = TIMER_PERIODIC_MODE;
        break;

    case CLOCK_TIMER_MODE_ONESHOT:
        u32OpMode = TIMER_ONESHOT_MODE;
        break;

    default:
        goto exit_nu_timer_start;
    }

    TIMER_SET_CMP_VALUE(psNuTmr->idx, cnt);
    TIMER_SET_OPMODE(psNuTmr->idx, u32OpMode);
    TIMER_EnableInt(psNuTmr->idx);
    rt_hw_interrupt_umask(psNuTmr->irqn);

    TIMER_Start(psNuTmr->idx);

    ret = RT_EOK;

exit_nu_timer_start:

    return ret;
}

static void nu_timer_stop(rt_clock_timer_t *timer)
{
    nu_timer_t psNuTmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    rt_hw_interrupt_mask(psNuTmr->irqn);
    TIMER_DisableInt(psNuTmr->idx);
    TIMER_Stop(psNuTmr->idx);
    TIMER_ClearCounter(psNuTmr->idx);
}

static rt_uint32_t nu_timer_count_get(rt_clock_timer_t *timer)
{
    nu_timer_t psNuTmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    return TIMER_GetCounter(psNuTmr->idx);
}

static rt_err_t nu_timer_control(rt_clock_timer_t *timer, rt_uint32_t cmd, void *args)
{
    rt_err_t ret = RT_EOK;
    nu_timer_t psNuTmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    switch (cmd)
    {
    case CLOCK_TIMER_CTRL_FREQ_SET:
    {
        uint32_t clk;
        uint32_t freq;
        uint32_t pre;

        if (args == RT_NULL)
        {
            return -RT_EINVAL;
        }

        freq = *((uint32_t *)args);
        clk = TIMER_GetModuleClock(psNuTmr->idx);
        if (freq == 0 || freq > clk)
        {
            return -RT_EINVAL;
        }
        pre = (clk / freq) - 1U;
        if (pre > 0xFFU)
        {
            return -RT_EINVAL;
        }
        TIMER_SET_PRESCALE_VALUE(psNuTmr->idx, pre);
        *((uint32_t *)args) = clk / (pre + 1U);
    }
    break;

    case CLOCK_TIMER_CTRL_STOP:
        nu_timer_stop(timer);
        break;

    default:
        ret = -RT_EINVAL;
        break;
    }

    return ret;
}

/**
 * TIMER interrupt service routine
 */
static void nu_timer_isr(int vector, void *param)
{
    nu_timer_t psNuTmr = NU_TIMER_DEVICE(param);
    RT_ASSERT(psNuTmr != RT_NULL);

    if (TIMER_GetIntFlag(psNuTmr->idx))
    {
        TIMER_ClearIntFlag(psNuTmr->idx);
        rt_clock_timer_isr(&psNuTmr->parent);
    }
}

static int rt_hw_timer_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;
    for (i = (TIMER_START + 1); i < TIMER_CNT; i++)
    {
        uint32_t timer_clk;

        nu_sys_ipclk_enable(nu_timer_arr[i].clkidx);

        nu_sys_ip_reset(nu_timer_arr[i].rstidx);

        timer_clk = TIMER_GetModuleClock(nu_timer_arr[i].idx);
        nu_timer_arr[i].info.maxfreq = timer_clk;
        nu_timer_arr[i].info.minfreq = timer_clk / 256U;
        nu_timer_arr[i].info.maxcnt  = 0xFFFFFFU;
        nu_timer_arr[i].info.cntmode = CLOCK_TIMER_CNTMODE_UP;

        /* Register Timer information. */
        nu_timer_arr[i].parent.info = &nu_timer_arr[i].info;

        /* Register Timer operation. */
        nu_timer_arr[i].parent.ops = &nu_timer_ops;

        /* Register Timer interrupt service routine. */
        rt_hw_interrupt_install(nu_timer_arr[i].irqn, nu_timer_isr, &nu_timer_arr[i], nu_timer_arr[i].name);

        /* Register RT clock_timer device. */
        ret = rt_clock_timer_register(&nu_timer_arr[i].parent, nu_timer_arr[i].name, &nu_timer_arr[i]);
        RT_ASSERT(ret == RT_EOK);
    }
    return 0;
}
INIT_BOARD_EXPORT(rt_hw_timer_init);
