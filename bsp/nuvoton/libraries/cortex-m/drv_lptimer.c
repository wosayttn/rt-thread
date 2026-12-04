/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(BSP_USING_LPTMR) && defined(RT_USING_CLOCK_TIME)

#include "NuMicro.h"
#include <rtdevice.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.lptmr"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define NU_LPTMR_DEVICE(timer)  (nu_lptmr_t)(timer)

#if defined(SYS_LPTMR0RST)
    #define NU_LPTMR_RST(_idx)  SYS_LPTMR##_idx##RST
#else
    #define NU_LPTMR_RST(_idx)  LPTMR##_idx##_RST
#endif

/* Types / Structures ---------------------------------------------------------*/
enum
{
    LPTMR_START = -1,
#if defined(BSP_USING_LPTMR0)
    LPTMR0_IDX,
#endif
#if defined(BSP_USING_LPTMR1)
    LPTMR1_IDX,
#endif
    LPTMR_CNT
};

struct nu_lptmr
{
    rt_clock_timer_t parent;
    char *name;
    LPTMR_T *base;
    IRQn_Type irqn;
    uint32_t rstidx;
    uint64_t modid;
};
typedef struct nu_lptmr *nu_lptmr_t;

/* Static Function Prototypes ------------------------------------------------*/
static void nu_lptmr_init(rt_clock_timer_t *timer, rt_uint32_t state);
static rt_err_t nu_lptmr_start(rt_clock_timer_t *timer, rt_uint32_t cnt, rt_clock_timer_mode_t opmode);
static void nu_lptmr_stop(rt_clock_timer_t *timer);
static rt_uint32_t nu_lptmr_count_get(rt_clock_timer_t *timer);
static rt_err_t nu_lptmr_control(rt_clock_timer_t *timer, rt_uint32_t cmd, void *args);

/* Static Variables ----------------------------------------------------------*/
static struct nu_lptmr nu_lptmr_arr[] =
{
#if defined(BSP_USING_LPTMR0)
    { .name = "lptmr0", .base = LPTMR0, .irqn = LPTMR0_IRQn, .rstidx = NU_LPTMR_RST(0), .modid = LPTMR0_MODULE },
#endif
#if defined(BSP_USING_LPTMR1)
    { .name = "lptmr1", .base = LPTMR1, .irqn = LPTMR1_IRQn, .rstidx = NU_LPTMR_RST(1), .modid = LPTMR1_MODULE },
#endif
};

static struct rt_clock_timer_info nu_lptmr_info =
{
    12000000,               /* maximum count frequency */
    46875,                  /* minimum count frequency */
    0xFFFFFF,               /* the maximum counter value */
    CLOCK_TIMER_CNTMODE_UP, /* Increment count mode */
};

static struct rt_clock_timer_ops nu_lptmr_ops =
{
    nu_lptmr_init,
    nu_lptmr_start,
    nu_lptmr_stop,
    nu_lptmr_count_get,
    nu_lptmr_control
};

/* Functions Implementation --------------------------------------------------*/
static void nu_lptmr_init(rt_clock_timer_t *timer, rt_uint32_t state)
{
    nu_lptmr_t psNuTmr = NU_LPTMR_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    if (state == 1)
    {
        uint32_t timer_clk;
        struct rt_clock_timer_info *info = &nu_lptmr_info;

        timer_clk = LPTMR_GetModuleClock(psNuTmr->base);
        info->maxfreq = timer_clk;
        info->minfreq = timer_clk / 256;
        LPTMR_Open(psNuTmr->base, LPTMR_ONESHOT_MODE, 1);
        LPTMR_EnableInt(psNuTmr->base);
        NVIC_EnableIRQ(psNuTmr->irqn);
    }
    else
    {
        NVIC_DisableIRQ(psNuTmr->irqn);
        LPTMR_DisableInt(psNuTmr->base);
        LPTMR_Close(psNuTmr->base);
    }
}

static rt_err_t nu_lptmr_start(rt_clock_timer_t *timer, rt_uint32_t cnt, rt_clock_timer_mode_t opmode)
{
    rt_err_t ret = RT_EINVAL;
    rt_uint32_t u32OpMode;
    nu_lptmr_t psNuTmr = NU_LPTMR_DEVICE(timer);

    RT_ASSERT(psNuTmr != RT_NULL);

    if (cnt <= 1 || cnt > 0xFFFFFF)
    {
        goto exit_nu_lptmr_start;
    }

    switch (opmode)
    {
    case CLOCK_TIMER_MODE_PERIOD:
        u32OpMode = LPTMR_PERIODIC_MODE;
        break;

    case CLOCK_TIMER_MODE_ONESHOT:
        u32OpMode = LPTMR_ONESHOT_MODE;
        break;

    default:
        goto exit_nu_lptmr_start;
    }

    LPTMR_SET_CMP_VALUE(psNuTmr->base, cnt);
    LPTMR_SET_OPMODE(psNuTmr->base, u32OpMode);
    LPTMR_EnableInt(psNuTmr->base);
    NVIC_EnableIRQ(psNuTmr->irqn);
    LPTMR_Start(psNuTmr->base);

    ret = RT_EOK;

exit_nu_lptmr_start:
    return -(ret);
}

static void nu_lptmr_stop(rt_clock_timer_t *timer)
{
    nu_lptmr_t psNuTmr = NU_LPTMR_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    NVIC_DisableIRQ(psNuTmr->irqn);
    LPTMR_DisableInt(psNuTmr->base);
    LPTMR_Stop(psNuTmr->base);
    LPTMR_ResetCounter(psNuTmr->base);
}

static rt_uint32_t nu_lptmr_count_get(rt_clock_timer_t *timer)
{
    nu_lptmr_t psNuTmr = NU_LPTMR_DEVICE(timer);
    RT_ASSERT(psNuTmr != RT_NULL);

    return LPTMR_GetCounter(psNuTmr->base);
}

static rt_err_t nu_lptmr_control(rt_clock_timer_t *timer, rt_uint32_t cmd, void *args)
{
    rt_err_t ret = RT_EOK;
    nu_lptmr_t psNuTmr = NU_LPTMR_DEVICE(timer);

    RT_ASSERT(psNuTmr != RT_NULL);

    switch (cmd)
    {
    case CLOCK_TIMER_CTRL_FREQ_SET:
    {
        uint32_t clk;
        uint32_t pre;

        clk = LPTMR_GetModuleClock(psNuTmr->base);
        pre = clk / *((uint32_t *)args) - 1;
        LPTMR_SET_PRESCALE_VALUE(psNuTmr->base, pre);
        *((uint32_t *)args) = clk / (pre + 1);
    }
    break;

    case CLOCK_TIMER_CTRL_STOP:
        LPTMR_Stop(psNuTmr->base);
        break;

    default:
        ret = RT_EINVAL;
        break;
    }

    return -(ret);
}

static void nu_lptmr_isr(nu_lptmr_t psNuTmr)
{
    RT_ASSERT(psNuTmr != RT_NULL);

    if (LPTMR_GetIntFlag(psNuTmr->base))
    {
        LPTMR_ClearIntFlag(psNuTmr->base);
        rt_clock_timer_isr(&psNuTmr->parent);
    }
}

#if defined(BSP_USING_LPTMR0)
void LPTMR0_IRQHandler(void)
{
    rt_interrupt_enter();
    nu_lptmr_isr(&nu_lptmr_arr[LPTMR0_IDX]);
    rt_interrupt_leave();
}
#endif

#if defined(BSP_USING_LPTMR1)
void LPTMR1_IRQHandler(void)
{
    rt_interrupt_enter();
    nu_lptmr_isr(&nu_lptmr_arr[LPTMR1_IDX]);
    rt_interrupt_leave();
}
#endif

static int rt_hw_lptmr_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    for (i = (LPTMR_START + 1); i < LPTMR_CNT; i++)
    {
        CLK_EnableModuleClock(nu_lptmr_arr[i].modid);
        SYS_ResetModule(nu_lptmr_arr[i].rstidx);

        nu_lptmr_arr[i].parent.info = &nu_lptmr_info;
        nu_lptmr_arr[i].parent.ops  = &nu_lptmr_ops;

        ret = rt_clock_timer_register(&nu_lptmr_arr[i].parent, nu_lptmr_arr[i].name, &nu_lptmr_arr[i]);
        RT_ASSERT(ret == RT_EOK);
    }

    return 0;
}
INIT_BOARD_EXPORT(rt_hw_lptmr_init);

#endif /* BSP_USING_LPTMR && RT_USING_CLOCK_TIME */
