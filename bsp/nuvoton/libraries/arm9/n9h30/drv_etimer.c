/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.etimer"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define NU_TIMER_DEVICE(etimer) (nu_etimer_t)(etimer)

enum
{
    ETIMER_START = -1,
#if defined(BSP_USING_ETIMER0)
    ETIMER0_IDX,
#endif
#if defined(BSP_USING_ETIMER1)
    ETIMER1_IDX,
#endif
#if defined(BSP_USING_ETIMER2)
    ETIMER2_IDX,
#endif
#if defined(BSP_USING_ETIMER3)
    ETIMER3_IDX,
#endif
    ETIMER_CNT
};

/* Private typedef --------------------------------------------------------------*/
struct nu_etimer
{
    rt_clock_timer_t  parent;
    struct rt_clock_timer_info info;
    char         *name;
    uint32_t      idx;
    IRQn_Type     irqn;
    E_SYS_IPRST   rstidx;
    E_SYS_IPCLK   clkidx;
};
typedef struct nu_etimer *nu_etimer_t;

/* Private functions ------------------------------------------------------------*/
static void nu_etimer_init(rt_clock_timer_t *timer, rt_uint32_t state);
static rt_err_t nu_etimer_start(rt_clock_timer_t *timer, rt_uint32_t cnt, rt_clock_timer_mode_t opmode);
static void nu_etimer_stop(rt_clock_timer_t *timer);
static rt_uint32_t nu_etimer_count_get(rt_clock_timer_t *timer);
static rt_err_t nu_etimer_control(rt_clock_timer_t *timer, rt_uint32_t cmd, void *args);

/* Public functions -------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
static struct nu_etimer nu_etimer_arr [] =
{
#if defined(BSP_USING_ETIMER0)
    {
        .name = "etmr0",
        .idx  = 0,
        .irqn = IRQ_ETMR0,
        .rstidx = ETIMER0RST,
        .clkidx = ETIMER0CKEN,
    },
#endif
#if defined(BSP_USING_ETIMER1)
    {
        .name = "etmr1",
        .idx  = 1,
        .irqn = IRQ_ETMR1,
        .rstidx = ETIMER1RST,
        .clkidx = ETIMER1CKEN,
    },
#endif
#if defined(BSP_USING_ETIMER2)
    {
        .name = "etmr2",
        .idx  = 2,
        .irqn = IRQ_ETMR2,
        .rstidx = ETIMER2RST,
        .clkidx = ETIMER2CKEN,
    },
#endif
#if defined(BSP_USING_ETIMER3)
    {
        .name = "etmr3",
        .idx  = 3,
        .irqn = IRQ_ETMR3,
        .rstidx = ETIMER3RST,
        .clkidx = ETIMER3CKEN,
    },
#endif
};

static const struct rt_clock_timer_ops nu_etimer_ops =
{
    nu_etimer_init,
    nu_etimer_start,
    nu_etimer_stop,
    nu_etimer_count_get,
    nu_etimer_control
};

/* Functions define ------------------------------------------------------------*/
static void nu_etimer_init(rt_clock_timer_t *timer, rt_uint32_t state)
{
    nu_etimer_t psNuETmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuETmr != RT_NULL);

    if (1 == state)
    {
        uint32_t timer_clk;

        timer_clk = ETIMER_GetModuleClock(psNuETmr->idx);
        psNuETmr->info.maxfreq = timer_clk;
        psNuETmr->info.minfreq = timer_clk / 256;
        ETIMER_Open(psNuETmr->idx, ETIMER_ONESHOT_MODE, 1);
        ETIMER_Stop(psNuETmr->idx);
        ETIMER_EnableInt(psNuETmr->idx);
        rt_hw_interrupt_umask(psNuETmr->irqn);
    }
    else
    {
        rt_hw_interrupt_mask(psNuETmr->irqn);
        ETIMER_DisableInt(psNuETmr->idx);
        ETIMER_Close(psNuETmr->idx);
    }
}

static rt_err_t nu_etimer_start(rt_clock_timer_t *timer, rt_uint32_t cnt, rt_clock_timer_mode_t opmode)
{
    rt_err_t ret = -RT_EINVAL;
    rt_uint32_t u32OpMode;

    nu_etimer_t psNuETmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuETmr != RT_NULL);

    if (cnt <= 1 || cnt > 0xFFFFFF)
    {
        goto exit_nu_etimer_start;
    }

    switch (opmode)
    {
    case CLOCK_TIMER_MODE_PERIOD:
        u32OpMode = ETIMER_PERIODIC_MODE;
        break;

    case CLOCK_TIMER_MODE_ONESHOT:
        u32OpMode = ETIMER_ONESHOT_MODE;
        break;

    default:
        goto exit_nu_etimer_start;
    }

    ETIMER_SET_CMP_VALUE(psNuETmr->idx, cnt);
    ETIMER_SET_OPMODE(psNuETmr->idx, u32OpMode);
    ETIMER_EnableInt(psNuETmr->idx);
    rt_hw_interrupt_umask(psNuETmr->irqn);

    ETIMER_Start(psNuETmr->idx);

    ret = RT_EOK;

exit_nu_etimer_start:

    return ret;
}

static void nu_etimer_stop(rt_clock_timer_t *timer)
{
    nu_etimer_t psNuETmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuETmr != RT_NULL);

    rt_hw_interrupt_mask(psNuETmr->irqn);
    ETIMER_DisableInt(psNuETmr->idx);
    ETIMER_Stop(psNuETmr->idx);
    ETIMER_ClearCounter(psNuETmr->idx);
}

static rt_uint32_t nu_etimer_count_get(rt_clock_timer_t *timer)
{
    nu_etimer_t psNuETmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuETmr != RT_NULL);

    return ETIMER_GetCounter(psNuETmr->idx);
}

static rt_err_t nu_etimer_control(rt_clock_timer_t *timer, rt_uint32_t cmd, void *args)
{
    rt_err_t ret = RT_EOK;
    nu_etimer_t psNuETmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuETmr != RT_NULL);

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
        clk = ETIMER_GetModuleClock(psNuETmr->idx);
        if (freq == 0 || freq > clk)
        {
            return -RT_EINVAL;
        }
        pre = (clk / freq) - 1U;
        if (pre > 0xFFU)
        {
            return -RT_EINVAL;
        }
        ETIMER_SET_PRESCALE_VALUE(psNuETmr->idx, pre);
        *((uint32_t *)args) = clk / (pre + 1U);
    }
    break;

    case CLOCK_TIMER_CTRL_STOP:
        nu_etimer_stop(timer);
        break;

    default:
        ret = -RT_EINVAL;
        break;
    }

    return ret;
}

/**
 * ETIMER interrupt service routine
 */
static void nu_etimer_isr(int vector, void *param)
{
    nu_etimer_t psNuETmr = NU_TIMER_DEVICE(param);
    RT_ASSERT(psNuETmr != RT_NULL);

    if (ETIMER_GetIntFlag(psNuETmr->idx))
    {
        ETIMER_ClearIntFlag(psNuETmr->idx);
        rt_clock_timer_isr(&psNuETmr->parent);
    }
}

static int rt_hw_etimer_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;
    for (i = (ETIMER_START + 1); i < ETIMER_CNT; i++)
    {
        uint32_t timer_clk;

        nu_sys_ipclk_enable(nu_etimer_arr[i].clkidx);

        nu_sys_ip_reset(nu_etimer_arr[i].rstidx);

        timer_clk = ETIMER_GetModuleClock(nu_etimer_arr[i].idx);
        nu_etimer_arr[i].info.maxfreq = timer_clk;
        nu_etimer_arr[i].info.minfreq = timer_clk / 256U;
        nu_etimer_arr[i].info.maxcnt  = 0xFFFFFFU;
        nu_etimer_arr[i].info.cntmode = CLOCK_TIMER_CNTMODE_UP;

        /* Register Etimer information. */
        nu_etimer_arr[i].parent.info = &nu_etimer_arr[i].info;

        /* Register Etimer operation. */
        nu_etimer_arr[i].parent.ops = &nu_etimer_ops;

        /* Register Etimer interrupt service routine. */
        rt_hw_interrupt_install(nu_etimer_arr[i].irqn, nu_etimer_isr, &nu_etimer_arr[i], nu_etimer_arr[i].name);

        /* Register RT clock_timer device. */
        ret = rt_clock_timer_register(&nu_etimer_arr[i].parent, nu_etimer_arr[i].name, &nu_etimer_arr[i]);
        RT_ASSERT(ret == RT_EOK);
    }
    return 0;
}
INIT_BOARD_EXPORT(rt_hw_etimer_init);
