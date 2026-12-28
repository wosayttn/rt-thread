/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_TIMER) && defined(RT_USING_CLOCK_TIME)

#include "NuMicro.h"
#include "drv_sys.h"
#include <rtdevice.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.timer"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define NU_TIMER_DEVICE(timer)  ((nu_timer_t)(timer))
#define DEFINE_NU_TIMER(_idx)           \
    {                                   \
        .name = "timer" #_idx,          \
        .base = TIMER##_idx,            \
        .irqn = TMR##_idx##_IRQn,       \
        .rstidx = TMR##_idx##_RST,      \
        .modid = TMR##_idx##_MODULE     \
    }

/* Types / Structures ---------------------------------------------------------*/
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
#if defined(BSP_USING_TIMER4)
    TIMER4_IDX,
#endif
#if defined(BSP_USING_TIMER5)
    TIMER5_IDX,
#endif
#if defined(BSP_USING_TIMER6)
    TIMER6_IDX,
#endif
#if defined(BSP_USING_TIMER7)
    TIMER7_IDX,
#endif
#if defined(BSP_USING_TIMER8)
    TIMER8_IDX,
#endif
#if defined(BSP_USING_TIMER9)
    TIMER9_IDX,
#endif
#if defined(BSP_USING_TIMER10)
    TIMER10_IDX,
#endif
#if defined(BSP_USING_TIMER11)
    TIMER11_IDX,
#endif
    TIMER_CNT
};

struct nu_timer
{
    rt_clock_timer_t           parent;
    struct rt_clock_timer_info info;
    const char                *name;
    TIMER_T                   *base;
    IRQn_Type                  irqn;
    uint32_t                   rstidx;
    uint32_t                   modid;
};
typedef struct nu_timer *nu_timer_t;

/* Static Function Prototypes ------------------------------------------------*/
static void nu_timer_init(rt_clock_timer_t *timer, rt_uint32_t state);
static rt_err_t nu_timer_start(rt_clock_timer_t *timer, rt_uint32_t cnt, rt_clock_timer_mode_t opmode);
static void nu_timer_stop(rt_clock_timer_t *timer);
static rt_uint32_t nu_timer_count_get(rt_clock_timer_t *timer);
static rt_err_t nu_timer_control(rt_clock_timer_t *timer, rt_uint32_t cmd, void *args);
static void nu_timer_isr(int vector, void *param);

/* Static Variables ----------------------------------------------------------*/
static struct nu_timer nu_timer_arr[] =
{
#if defined(BSP_USING_TIMER0)
    DEFINE_NU_TIMER(0),
#endif
#if defined(BSP_USING_TIMER1)
    DEFINE_NU_TIMER(1),
#endif
#if defined(BSP_USING_TIMER2)
    DEFINE_NU_TIMER(2),
#endif
#if defined(BSP_USING_TIMER3)
    DEFINE_NU_TIMER(3),
#endif
#if defined(BSP_USING_TIMER4)
    DEFINE_NU_TIMER(4),
#endif
#if defined(BSP_USING_TIMER5)
    DEFINE_NU_TIMER(5),
#endif
#if defined(BSP_USING_TIMER6)
    DEFINE_NU_TIMER(6),
#endif
#if defined(BSP_USING_TIMER7)
    DEFINE_NU_TIMER(7),
#endif
#if defined(BSP_USING_TIMER8)
    DEFINE_NU_TIMER(8),
#endif
#if defined(BSP_USING_TIMER9)
    DEFINE_NU_TIMER(9),
#endif
#if defined(BSP_USING_TIMER10)
    DEFINE_NU_TIMER(10),
#endif
#if defined(BSP_USING_TIMER11)
    DEFINE_NU_TIMER(11),
#endif
};

static const struct rt_clock_timer_info nu_timer_info_default =
{
    __HXT,                  /* maximum count frequency */
    (__HXT / 256),          /* minimum count frequency */
    0xFFFFFF,               /* the maximum counter value */
    CLOCK_TIMER_CNTMODE_UP, /* Increment or Decreasing count mode */
};

static const struct rt_clock_timer_ops nu_timer_ops =
{
    nu_timer_init,
    nu_timer_start,
    nu_timer_stop,
    nu_timer_count_get,
    nu_timer_control
};

/* Functions Implementation --------------------------------------------------*/
static void nu_timer_init(rt_clock_timer_t *timer, rt_uint32_t state)
{
    nu_timer_t psNuTmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    if (1U == state)
    {
        uint32_t timer_clk;

        timer_clk = TIMER_GetModuleClock(psNuTmr->base);
        psNuTmr->info.maxfreq = (rt_int32_t)timer_clk;
        psNuTmr->info.minfreq = (rt_int32_t)(timer_clk / 256U);
        TIMER_Open(psNuTmr->base, TIMER_ONESHOT_MODE, 1);
        TIMER_Stop(psNuTmr->base);
        TIMER_EnableInt(psNuTmr->base);
        rt_hw_interrupt_umask(psNuTmr->irqn);
    }
    else
    {
        rt_hw_interrupt_mask(psNuTmr->irqn);
        TIMER_DisableInt(psNuTmr->base);
        TIMER_Close(psNuTmr->base);
    }
}

static rt_err_t nu_timer_start(rt_clock_timer_t *timer, rt_uint32_t cnt, rt_clock_timer_mode_t opmode)
{
    rt_err_t ret = -RT_EINVAL;
    rt_uint32_t u32OpMode;

    nu_timer_t psNuTmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    if (cnt <= 1U || cnt > 0xFFFFFFU)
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

    TIMER_SET_CMP_VALUE(psNuTmr->base, cnt);
    TIMER_SET_OPMODE(psNuTmr->base, u32OpMode);
    TIMER_EnableInt(psNuTmr->base);
    rt_hw_interrupt_umask(psNuTmr->irqn);

    TIMER_Start(psNuTmr->base);

    ret = RT_EOK;

exit_nu_timer_start:

    return ret;
}

static void nu_timer_stop(rt_clock_timer_t *timer)
{
    nu_timer_t psNuTmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    rt_hw_interrupt_mask(psNuTmr->irqn);
    TIMER_DisableInt(psNuTmr->base);
    TIMER_Stop(psNuTmr->base);
    TIMER_ResetCounter(psNuTmr->base);
}

static rt_uint32_t nu_timer_count_get(rt_clock_timer_t *timer)
{
    nu_timer_t psNuTmr = NU_TIMER_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    return TIMER_GetCounter(psNuTmr->base);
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
            ret = -RT_EINVAL;
            break;
        }

        freq = *((uint32_t *)args);
        clk = TIMER_GetModuleClock(psNuTmr->base);
        if (freq == 0U || clk == 0U)
        {
            ret = -RT_EINVAL;
            break;
        }

        pre = (freq >= clk) ? 0U : ((clk / freq) - 1U);
        if (pre > 255U)
        {
            pre = 255U;
        }
        TIMER_SET_PRESCALE_VALUE(psNuTmr->base, pre);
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

static void nu_timer_isr(int vector, void *param)
{
    nu_timer_t psNuTmr = NU_TIMER_DEVICE(param);

    RT_UNUSED(vector);
    RT_ASSERT(psNuTmr != RT_NULL);

    if (TIMER_GetIntFlag(psNuTmr->base))
    {
        TIMER_ClearIntFlag(psNuTmr->base);
        rt_clock_timer_isr(&psNuTmr->parent);
    }
}

int rt_hw_timer_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    for (i = (TIMER_START + 1); i < TIMER_CNT; i++)
    {
        CLK_EnableModuleClock(nu_timer_arr[i].modid);
        SYS_ResetModule(nu_timer_arr[i].rstidx);

        /* Register Timer information. */
        nu_timer_arr[i].info = nu_timer_info_default;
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

#endif /* defined(BSP_USING_TIMER) && defined(RT_USING_CLOCK_TIME) */
