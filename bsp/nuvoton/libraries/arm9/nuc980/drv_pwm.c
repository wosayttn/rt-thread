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

#if defined(BSP_USING_PWM0) || defined(BSP_USING_PWM1)
#define NU_PWM_HAS_INSTANCE 1
#endif

enum
{
    PWM_START = -1,
#if defined(BSP_USING_PWM0)
    PWM0_IDX,
#endif
#if defined(BSP_USING_PWM1)
    PWM1_IDX,
#endif
    PWM_CNT
};

#define NU_PWM_BA_DISTANCE (PWM1_BA - PWM0_BA)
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

#if defined(NU_PWM_HAS_INSTANCE)
static struct nu_pwm nu_pwm_arr[] = {
#if defined(BSP_USING_PWM0)
    {
        .name = "pwm0",
        .base_addr = PWM0_BA,
        .rstidx = PWM0RST,
        .clkidx = PWM0CKEN,
    },
#endif

#if defined(BSP_USING_PWM1)
    {
        .name = "pwm1",
        .base_addr = PWM1_BA,
        .rstidx = PWM1RST,
        .clkidx = PWM1CKEN,
    },
#endif
}; /* pwm nu_pwm */
#endif /* NU_PWM_HAS_INSTANCE */

static rt_err_t nu_pwm_control(struct rt_device_pwm *device, int cmd, void *arg);

static const struct rt_pwm_ops nu_pwm_ops = {
    .control = nu_pwm_control
};

static rt_err_t nu_pwm_enable(struct rt_device_pwm *device, struct rt_pwm_configuration *config, rt_bool_t enable)
{
    nu_pwm_t psNuPWM = (nu_pwm_t)device;

    rt_err_t result = RT_EOK;
    rt_uint32_t ch = config->channel;

    if (enable == RT_TRUE)
    {
        uint32_t u32RegAdrrPCR = psNuPWM->base_addr + 0x8;
        uint32_t u32PCRChAlign = (!ch) ? 0x9 : (0x9 << (4 + ch * 4));

        /* Period and enable channel. */
        outpw(u32RegAdrrPCR, inpw(u32RegAdrrPCR) | u32PCRChAlign);
    }
    else
    {
        uint32_t u32RegAdrrPCR = psNuPWM->base_addr + 0x8;
        uint32_t u32PCRChAlign = (!ch) ? 0x1 : (0x1 << (4 + ch * 4));

        outpw(u32RegAdrrPCR, inpw(u32RegAdrrPCR) & ~u32PCRChAlign);
    }

    return result;
}

static rt_err_t nu_pwm_get(struct rt_device_pwm *device, struct rt_pwm_configuration *config)
{
    nu_pwm_t psNuPWM = (nu_pwm_t)device;
    uint32_t u32RegAdrrPPR = psNuPWM->base_addr;
    uint32_t u32RegAdrrCSR = psNuPWM->base_addr + 0x04;
    uint32_t u32RegAdrrCNR = psNuPWM->base_addr + 0xC + (config->channel * 0xC);
    uint32_t u32RegAdrrCMR = psNuPWM->base_addr + 0x10 + (config->channel * 0xC);
    uint32_t u32PWMSrcClk = sysGetClock(SYS_PCLK2) * 1000000U;
    uint32_t u32CMR, u32CNR;
    uint32_t u32Prescale, u32Divider;
    rt_uint64_t period_ns;

    if (u32PWMSrcClk == 0U)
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

    period_ns = ((rt_uint64_t)u32Prescale * (rt_uint64_t)u32Divider * (rt_uint64_t)u32CNR * 1000000000ULL) / u32PWMSrcClk;
    config->period = (rt_uint32_t)period_ns;
    config->pulse = (rt_uint32_t)((period_ns * u32CMR) / u32CNR);

    LOG_I("%s %d %d %d\n", psNuPWM->name, config->channel, config->period, config->pulse);

    return RT_EOK;
}

static rt_err_t nu_pwm_config_ns(uint32_t u32PwmBaseAddr, uint32_t u32ChannelNum, uint32_t u32PeriodNs, uint32_t u32PulseNs)
{
    uint8_t u8Divider = 1, u8Prescale = 0xFF;
    uint32_t u32CNR = 0x10000U;
    uint32_t u32CMR = 0U;
    uint32_t u32RegAdrrPPR = u32PwmBaseAddr;
    uint32_t u32RegAdrrCSR = u32PwmBaseAddr + 0x04;
    uint32_t u32RegAdrrCNR = u32PwmBaseAddr + 0xC + (u32ChannelNum * 0xC);
    uint32_t u32RegAdrrCMR = u32PwmBaseAddr + 0x10 + (u32ChannelNum * 0xC);
    uint32_t u32PWMSrcClk = sysGetClock(SYS_PCLK2) * 1000000U;
    rt_uint64_t total_cycles;
    rt_bool_t found = RT_FALSE;

    if ((u32ChannelNum >= NU_PWM_CHANNEL_NUM) || (u32PWMSrcClk == 0U) || (u32PeriodNs == 0U))
    {
        return -RT_EINVAL;
    }

    total_cycles = ((rt_uint64_t)u32PWMSrcClk * (rt_uint64_t)u32PeriodNs) / 1000000000ULL;
    if (total_cycles < 2ULL)
    {
        return -RT_EINVAL;
    }

    /* clk divider could only be 1, 2, 4, 8, 16 */
    for (; u8Divider <= 16U; u8Divider <<= 1)
    {
        rt_uint64_t div_cycles = total_cycles / u8Divider;
        rt_uint64_t psc;

        if (div_cycles > (0x10000ULL * 0x100ULL))
        {
            continue;
        }

        psc = (div_cycles + 0xFFFFULL) / 0x10000ULL;
        if (psc < 2ULL)
        {
            psc = 2ULL;
        }
        if (psc > 0x100ULL)
        {
            continue;
        }

        u32CNR = (uint32_t)(div_cycles / psc);
        if (u32CNR == 0U)
        {
            u32CNR = 1U;
        }
        if (u32CNR <= 0x10000U)
        {
            u8Prescale = (uint8_t)psc;
            found = RT_TRUE;
            break;
        }
    }

    if (!found)
    {
        u8Divider = 16U;
        u8Prescale = 0xFFU;
        u32CNR = 0x10000U;
    }

    u32CMR = (uint32_t)(((rt_uint64_t)u32PulseNs * u32CNR) / u32PeriodNs);
    if (u32CMR > u32CNR)
    {
        u32CMR = u32CNR;
    }

    /* Convert to register encodings */
    u8Prescale -= 1U;
    u32CNR -= 1U;

    if (u8Divider == 1U)
    {
        u8Divider = 4U;
    }
    else if (u8Divider == 2U)
    {
        u8Divider = 0U;
    }
    else if (u8Divider == 4U)
    {
        u8Divider = 1U;
    }
    else if (u8Divider == 8U)
    {
        u8Divider = 2U;
    }
    else
    {
        u8Divider = 3U;
    }

    /* Every two channels share a prescaler */
    outpw(u32RegAdrrPPR, (inpw(u32RegAdrrPPR) & ~(0xFFUL << ((u32ChannelNum >> 1) * 8U))) | ((uint32_t)u8Prescale << ((u32ChannelNum >> 1) * 8U)));

    /* Update CLKSEL in specified channel in CSR field. */
    outpw(u32RegAdrrCSR, (inpw(u32RegAdrrCSR) & ~(0x7UL << (4U * u32ChannelNum))) | ((uint32_t)u8Divider << (4U * u32ChannelNum)));

    outpw(u32RegAdrrCMR, (u32CMR == 0U) ? 0U : (u32CMR - 1U));
    outpw(u32RegAdrrCNR, u32CNR);

    return RT_EOK;
}

static rt_err_t nu_pwm_set(struct rt_device_pwm *device, struct rt_pwm_configuration *config)
{
    nu_pwm_t psNuPWM = (nu_pwm_t)device;

    if ((config->period == 0U) || (config->pulse > config->period))
    {
        return -RT_EINVAL;
    }

    return nu_pwm_config_ns(psNuPWM->base_addr, config->channel, config->period, config->pulse);
}

static rt_err_t nu_pwm_control(struct rt_device_pwm *device, int cmd, void *arg)
{
    struct rt_pwm_configuration *config = (struct rt_pwm_configuration *)arg;

    RT_ASSERT(device != RT_NULL);
    if (config == RT_NULL)
    {
        return -RT_EINVAL;
    }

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
#if defined(NU_PWM_HAS_INSTANCE)
    rt_err_t ret;
    int i;

    for (i = (PWM_START + 1); i < PWM_CNT; i++)
    {
        nu_sys_ipclk_enable(nu_pwm_arr[i].clkidx);

        nu_sys_ip_reset(nu_pwm_arr[i].rstidx);

        ret = rt_device_pwm_register(&nu_pwm_arr[i].dev, nu_pwm_arr[i].name, &nu_pwm_ops, RT_NULL);
        RT_ASSERT(ret == RT_EOK);
    }
#endif /* NU_PWM_HAS_INSTANCE */

    return 0;
}
INIT_DEVICE_EXPORT(rt_hw_pwm_init);
