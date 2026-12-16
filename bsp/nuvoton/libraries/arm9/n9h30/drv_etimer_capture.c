/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.etimer_capture"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* Timer prescale setting. Since it will affect the pulse width of measure, it is recommended to set to 2. */
#define PSC_DIV     (2)

#define NU_TCAP_DEVICE(etimer) (nu_capture_t*)(etimer)
enum
{
    TCAP_START = -1,
#if defined(BSP_USING_ETIMER0_CAPTURE)
    TCAP0_IDX,
#endif
#if defined(BSP_USING_ETIMER1_CAPTURE)
    TCAP1_IDX,
#endif
#if defined(BSP_USING_ETIMER2_CAPTURE)
    TCAP2_IDX,
#endif
#if defined(BSP_USING_ETIMER3_CAPTURE)
    TCAP3_IDX,
#endif
    TCAP_CNT
};

/* Private typedef --------------------------------------------------------------*/
typedef struct _timer
{
    struct rt_inputcapture_device parent;
    char          *name;
    uint32_t       idx;
    IRQn_Type      irqn;
    E_SYS_IPRST    rstidx;
    E_SYS_IPCLK    clkidx;

    uint32_t       u32CurrentCnt;
} nu_capture_t;

/* Private functions ------------------------------------------------------------*/
static  rt_err_t nu_capture_init(struct rt_inputcapture_device *inputcapture);
static  rt_err_t nu_capture_open(struct rt_inputcapture_device *inputcapture);
static  rt_err_t nu_capture_close(struct rt_inputcapture_device *inputcapture);
static  rt_err_t nu_capture_get_pulsewidth(struct rt_inputcapture_device *inputcapture, rt_uint32_t *pulsewidth_us);

/* Public functions -------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
static nu_capture_t nu_etcap_arr [] =
{
#if defined(BSP_USING_ETIMER0_CAPTURE)
    {
        .name = "etmr0i0",
        .idx  = 0,
        .irqn = IRQ_ETMR0,
        .rstidx = ETIMER0RST,
        .clkidx = ETIMER0CKEN,
    },
#endif
#if defined(BSP_USING_ETIMER1_CAPTURE)
    {
        .name = "etmr1i0",
        .idx  = 1,
        .irqn = IRQ_ETMR1,
        .rstidx = ETIMER1RST,
        .clkidx = ETIMER1CKEN,
    },
#endif
#if defined(BSP_USING_ETIMER2_CAPTURE)
    {
        .name = "etmr2i0",
        .idx  = 2,
        .irqn = IRQ_ETMR2,
        .rstidx = ETIMER2RST,
        .clkidx = ETIMER2CKEN,
    },
#endif
#if defined(BSP_USING_ETIMER3_CAPTURE)
    {
        .name = "etmr3i0",
        .idx  = 3,
        .irqn = IRQ_ETMR3,
        .rstidx = ETIMER3RST,
        .clkidx = ETIMER3CKEN,
    },
#endif
};

static const struct rt_inputcapture_ops nu_capture_ops =
{
    .init   =   nu_capture_init,
    .open   =   nu_capture_open,
    .close  =   nu_capture_close,
    .get_pulsewidth =   nu_capture_get_pulsewidth,
};

/* Functions define ------------------------------------------------------------*/
static void nu_tcap_isr(int vector, void *param)
{
    nu_capture_t *psNuTCap = NU_TCAP_DEVICE(param);

    RT_ASSERT(psNuTCap != RT_NULL);

    if (ETIMER_GetCaptureIntFlag(psNuTCap->idx))
    {
        ETIMER_ClearCaptureIntFlag(psNuTCap->idx);

        /* Report capturing data and level. */
        psNuTCap->u32CurrentCnt = ETIMER_GetCaptureData(psNuTCap->idx);
        rt_hw_inputcapture_isr(&psNuTCap->parent, ETIMER_GetCaptureFallingEdgeFlag(psNuTCap->idx));
    }
}

static rt_err_t nu_capture_get_pulsewidth(struct rt_inputcapture_device *inputcapture, rt_uint32_t *pulsewidth_us)
{
    nu_capture_t *psNuTCap = NU_TCAP_DEVICE(inputcapture);

    RT_ASSERT(inputcapture != RT_NULL);
    RT_ASSERT(pulsewidth_us != RT_NULL);

    *pulsewidth_us = psNuTCap->u32CurrentCnt / PSC_DIV;

    return RT_EOK;
}

static rt_err_t nu_capture_init(struct rt_inputcapture_device *inputcapture)
{
    nu_capture_t *psNuTCap = NU_TCAP_DEVICE(inputcapture);

    RT_ASSERT(inputcapture != RT_NULL);

    nu_sys_ipclk_enable(psNuTCap->clkidx);
    nu_sys_ip_reset(psNuTCap->rstidx);

    return RT_EOK;
}

static int32_t cal_time_prescale(nu_capture_t *psNuTCap)
{
    uint32_t u32Clk = ETIMER_GetModuleClock(psNuTCap->idx);
    uint32_t u32Div = u32Clk / (1000000U * PSC_DIV);

    if (u32Div == 0 || (u32Div - 1U) > 0xFFU)
    {
        return -RT_EINVAL;
    }

    /* 1 tick = 1/PSC_DIV us */
    return (int32_t)(u32Div - 1U);
}

static rt_err_t nu_capture_open(struct rt_inputcapture_device *inputcapture)
{
    nu_capture_t *psNuTCap = NU_TCAP_DEVICE(inputcapture);
    int32_t pre;

    RT_ASSERT(inputcapture != RT_NULL);

    pre = cal_time_prescale(psNuTCap);
    if (pre < 0)
    {
        return -RT_EINVAL;
    }

    /* Configure timer and capture before enabling IRQ and starting. */
    ETIMER_ClearCounter(psNuTCap->idx);
    ETIMER_Open(psNuTCap->idx, ETIMER_CONTINUOUS_MODE, 1);
    ETIMER_Stop(psNuTCap->idx);
    ETIMER_SET_PRESCALE_VALUE(psNuTCap->idx, (uint32_t)pre);
    ETIMER_SET_CMP_VALUE(psNuTCap->idx, 0xFFFFFF);
    ETIMER_EnableCapture(psNuTCap->idx, ETIMER_CAPTURE_COUNTER_RESET_MODE, ETIMER_CAPTURE_RISING_THEN_FALLING_EDGE);
    ETIMER_ClearCaptureIntFlag(psNuTCap->idx);
    ETIMER_EnableCaptureInt(psNuTCap->idx);

    rt_hw_interrupt_umask(psNuTCap->irqn);
    ETIMER_Start(psNuTCap->idx);

    return RT_EOK;
}

static rt_err_t nu_capture_close(struct rt_inputcapture_device *inputcapture)
{
    nu_capture_t *psNuTCap = NU_TCAP_DEVICE(inputcapture);

    RT_ASSERT(inputcapture != RT_NULL);

    rt_hw_interrupt_mask(psNuTCap->irqn);
    ETIMER_Stop(psNuTCap->idx);
    ETIMER_DisableCaptureInt(psNuTCap->idx);
    ETIMER_DisableCapture(psNuTCap->idx);
    ETIMER_Close(psNuTCap->idx);
    nu_sys_ipclk_disable(psNuTCap->clkidx);

    return RT_EOK;
}

/* Init and register timer capture */
static int nu_etimer_capture_device_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    for (i = (TCAP_START + 1); i < TCAP_CNT; i++)
    {
        /* Register operations */
        nu_etcap_arr[i].parent.ops = &nu_capture_ops;

        /* Install ISR */
        rt_hw_interrupt_install(nu_etcap_arr[i].irqn, nu_tcap_isr, &nu_etcap_arr[i], nu_etcap_arr[i].name);

        /* Register inputcapture device */
        ret = rt_device_inputcapture_register(&nu_etcap_arr[i].parent, nu_etcap_arr[i].name, &nu_etcap_arr[i]);
        RT_ASSERT(ret == RT_EOK);
    }

    return 0;
}
INIT_DEVICE_EXPORT(nu_etimer_capture_device_init);
