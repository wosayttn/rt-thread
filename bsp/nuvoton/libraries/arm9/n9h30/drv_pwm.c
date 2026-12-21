/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.pwm"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

enum
{
    PWM_START = -1,
#if defined(BSP_USING_PWM0)
    PWM0_IDX,
#endif
    PWM_CNT
};

#define NU_PWM_BA_DISTANCE 0
#define NU_PWM_CHANNEL_NUM 4

struct nu_pwm
{
    struct rt_device_pwm dev;
    char *name;
    uint32_t base_addr;
    E_SYS_IPRST rstidx;
    E_SYS_IPCLK clkidx;
};

typedef struct nu_pwm *nu_pwm_t;

static struct nu_pwm nu_pwm_arr[] = {
#if defined(BSP_USING_PWM0)
    {
        .name = "pwm0",
        .base_addr = PWM_BA,
        .rstidx = PWMRST,
        .clkidx = PWMCKEN,
    },
#endif

}; /* pwm nu_pwm */

static rt_err_t nu_pwm_control(struct rt_device_pwm *device, int cmd, void *arg);

static const struct rt_pwm_ops nu_pwm_ops = {
    .control = nu_pwm_control
};

static rt_err_t nu_pwm_enable(struct rt_device_pwm *device, struct rt_pwm_configuration *config, rt_bool_t enable)
{
    nu_pwm_t psNuPWM = (nu_pwm_t)device;
    rt_uint32_t ch = config->channel;
    uint32_t u32RegAdrrPCR = psNuPWM->base_addr + 0x8U;
    rt_base_t level;

    level = rt_hw_interrupt_disable();
    if (enable == RT_TRUE)
    {
        uint32_t u32PCRChAlign = (!ch) ? 0x9U : (0x9U << (4U + ch * 4U));
        /* Period and enable channel. */
        outpw(u32RegAdrrPCR, inpw(u32RegAdrrPCR) | u32PCRChAlign);
    }
    else
    {
        uint32_t u32PCRChAlign = (!ch) ? 0x1U : (0x1U << (4U + ch * 4U));
        outpw(u32RegAdrrPCR, inpw(u32RegAdrrPCR) & ~u32PCRChAlign);
    }
    rt_hw_interrupt_enable(level);

    return RT_EOK;
}

static rt_err_t nu_pwm_get(struct rt_device_pwm *device, struct rt_pwm_configuration *config)
{
    nu_pwm_t psNuPWM = (nu_pwm_t)device;
    uint32_t u32RegAdrrPPR = psNuPWM->base_addr;
    uint32_t u32RegAdrrCSR = psNuPWM->base_addr + 0x04U;
    uint32_t u32RegAdrrCNR = psNuPWM->base_addr + 0xCU + (config->channel * 0xCU);
    uint32_t u32RegAdrrCMR = psNuPWM->base_addr + 0x10U + (config->channel * 0xCU);
    rt_uint64_t u64PWMSrcClk = (rt_uint64_t)sysGetClock(SYS_PCLK) * 1000000ULL;
    uint32_t u32CMR, u32CNR;
    uint32_t u32Prescale, u32Divider;
    rt_uint64_t u64PeriodNs;

    if (u64PWMSrcClk == 0ULL)
    {
        return -RT_ERROR;
    }

    u32CNR = inpw(u32RegAdrrCNR) + 1U;
    u32CMR = inpw(u32RegAdrrCMR) + 1U;
    u32Prescale = ((inpw(u32RegAdrrPPR) >> ((config->channel >> 1) * 8U)) & 0xFFU) + 1U;
    u32Divider = (inpw(u32RegAdrrCSR) >> (4U * config->channel)) & 0x7U;

    /* Re-convert register to real value */
    if (u32Divider == 4U)
    {
        u32Divider = 1U;
    }
    else if (u32Divider == 0U)
    {
        u32Divider = 2U;
    }
    else if (u32Divider == 1U)
    {
        u32Divider = 4U;
    }
    else if (u32Divider == 2U)
    {
        u32Divider = 8U;
    }
    else
    {
        u32Divider = 16U;
    }

    u64PeriodNs = (1000000000ULL * (rt_uint64_t)u32Prescale * (rt_uint64_t)u32Divider * (rt_uint64_t)u32CNR) / u64PWMSrcClk;
    config->period = (rt_uint32_t)u64PeriodNs;
    config->pulse = (rt_uint32_t)((u64PeriodNs * (rt_uint64_t)u32CMR) / (rt_uint64_t)u32CNR);

    LOG_D("%s ch%d period=%u pulse=%u", psNuPWM->name, config->channel, config->period, config->pulse);

    return RT_EOK;
}

static rt_err_t nu_pwm_set(struct rt_device_pwm *device, struct rt_pwm_configuration *config)
{
    nu_pwm_t psNuPWM = (nu_pwm_t)device;
    uint32_t u32ChannelNum = config->channel;
    uint32_t u32RegAdrrPPR = psNuPWM->base_addr;
    uint32_t u32RegAdrrCSR = psNuPWM->base_addr + 0x04U;
    uint32_t u32RegAdrrCNR = psNuPWM->base_addr + 0xCU + (u32ChannelNum * 0xCU);
    uint32_t u32RegAdrrCMR = psNuPWM->base_addr + 0x10U + (u32ChannelNum * 0xCU);
    rt_uint64_t u64PWMSrcClk = (rt_uint64_t)sysGetClock(SYS_PCLK) * 1000000ULL;
    rt_uint64_t u64TotalTicks;
    uint32_t u32Div, u32DivReg;
    uint32_t u32Prescale = 0;
    uint32_t u32CNR = 0;
    uint32_t u32CMR;
    rt_bool_t found = RT_FALSE;
    rt_base_t level;

    if (config->period == 0 || config->pulse > config->period || u64PWMSrcClk == 0ULL)
    {
        return -RT_EINVAL;
    }

    u64TotalTicks = (u64PWMSrcClk * (rt_uint64_t)config->period) / 1000000000ULL;
    if (u64TotalTicks < 2ULL)
    {
        return -RT_EINVAL;
    }

    /* PWM_Period = (Prescale+1) * Divider * (CNR+1) / PCLK; Prescale >= 2 (reg >= 1). */
    for (u32Div = 1U; u32Div <= 16U; u32Div <<= 1)
    {
        rt_uint64_t ticks_div = u64TotalTicks / u32Div;
        rt_uint64_t psc;
        rt_uint64_t cnr;

        if (ticks_div > (0x10000ULL * 0x100ULL))
        {
            continue;
        }

        psc = (ticks_div + 0xFFFFULL) / 0x10000ULL;
        if (psc < 2ULL)
        {
            psc = 2ULL;
        }
        if (psc > 256ULL)
        {
            continue;
        }

        cnr = ticks_div / psc;
        if (cnr == 0ULL)
        {
            cnr = 1ULL;
        }
        if (cnr <= 0x10000ULL)
        {
            u32Prescale = (uint32_t)(psc - 1ULL);
            u32CNR = (uint32_t)(cnr - 1ULL);
            found = RT_TRUE;
            break;
        }
    }

    if (!found)
    {
        return -RT_EINVAL;
    }

    if (u32Div == 1U)
    {
        u32DivReg = 4U;
    }
    else if (u32Div == 2U)
    {
        u32DivReg = 0U;
    }
    else if (u32Div == 4U)
    {
        u32DivReg = 1U;
    }
    else if (u32Div == 8U)
    {
        u32DivReg = 2U;
    }
    else
    {
        u32DivReg = 3U;
    }

    if (config->pulse == 0)
    {
        u32CMR = 0;
    }
    else
    {
        rt_uint64_t cmr = ((rt_uint64_t)config->pulse * (rt_uint64_t)(u32CNR + 1U)) / (rt_uint64_t)config->period;
        if (cmr > (rt_uint64_t)(u32CNR + 1U))
        {
            cmr = (rt_uint64_t)(u32CNR + 1U);
        }
        u32CMR = (cmr == 0ULL) ? 0U : (uint32_t)(cmr - 1ULL);
    }

    level = rt_hw_interrupt_disable();
    /* Every two channels share a prescaler */
    outpw(u32RegAdrrPPR, (inpw(u32RegAdrrPPR) & ~(0xFFU << ((u32ChannelNum >> 1) * 8U))) | (u32Prescale << ((u32ChannelNum >> 1) * 8U)));
    /* Update CLKSEL in specified channel in CSR field */
    outpw(u32RegAdrrCSR, (inpw(u32RegAdrrCSR) & ~(0x7U << (4U * u32ChannelNum))) | (u32DivReg << (4U * u32ChannelNum)));
    outpw(u32RegAdrrCMR, u32CMR);
    outpw(u32RegAdrrCNR, u32CNR);
    rt_hw_interrupt_enable(level);

    return RT_EOK;
}

static rt_err_t nu_pwm_control(struct rt_device_pwm *device, int cmd, void *arg)
{
    struct rt_pwm_configuration *config = (struct rt_pwm_configuration *)arg;

    RT_ASSERT(device != RT_NULL);
    RT_ASSERT(config != RT_NULL);

    if (config->channel >= NU_PWM_CHANNEL_NUM)
    {
        return -RT_EINVAL;
    }

    switch (cmd)
    {
    case PWM_CMD_ENABLE:
        return nu_pwm_enable(device, config, RT_TRUE);
    case PWM_CMD_DISABLE:
        return nu_pwm_enable(device, config, RT_FALSE);
    case PWM_CMD_SET:
        return nu_pwm_set(device, config);
    case PWM_CMD_GET:
        return nu_pwm_get(device, config);
    default:
        break;
    }

    return -RT_EINVAL;
}

static int rt_hw_pwm_init(void)
{
    rt_err_t ret;
    int i;

    for (i = (PWM_START + 1); i < PWM_CNT; i++)
    {
        nu_sys_ipclk_enable(nu_pwm_arr[i].clkidx);

        nu_sys_ip_reset(nu_pwm_arr[i].rstidx);

        ret = rt_device_pwm_register(&nu_pwm_arr[i].dev, nu_pwm_arr[i].name, &nu_pwm_ops, RT_NULL);
        RT_ASSERT(ret == RT_EOK);
    }

    return 0;
}
INIT_DEVICE_EXPORT(rt_hw_pwm_init);
