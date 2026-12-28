/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_EADC)

#include "NuMicro.h"
#include <rtdevice.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                     "drv.eadc"
#define DBG_TAG                     LOG_TAG
#include "drv_log.h"

#define DEF_EADC_MAX_CHANNEL_NUM    8

/* Types / Structures ---------------------------------------------------------*/
enum
{
    EADC_START = -1,
#if defined(BSP_USING_EADC0)
    EADC0_IDX,
#endif
    EADC_CNT
};

struct nu_eadc
{
    struct rt_adc_device parent;
    char                *name;
    EADC_T              *base;
    uint32_t             rstidx;
    uint32_t             modid;
    uint32_t             chnmask;
};
typedef struct nu_eadc *nu_eadc_t;

/* Static Function Prototypes ------------------------------------------------*/
static rt_err_t nu_eadc_enabled(struct rt_adc_device *device, rt_int8_t channel, rt_bool_t enabled);
static rt_err_t nu_get_eadc_value(struct rt_adc_device *device, rt_int8_t channel, rt_uint32_t *value);

/* Static Variables ----------------------------------------------------------*/
static struct nu_eadc nu_eadc_arr[] =
{
#if defined(BSP_USING_EADC0)
    { .name = "eadc0", .base = EADC0, .rstidx = EADC0_RST, .modid = EADC0_MODULE, .chnmask = 0 },
#endif
};

static const struct rt_adc_ops nu_adc_ops =
{
    .enabled        = nu_eadc_enabled,
    .convert        = nu_get_eadc_value,
    .get_resolution = RT_NULL,
    .get_vref       = RT_NULL,
};

/* Functions Implementation --------------------------------------------------*/
static rt_err_t nu_eadc_enabled(struct rt_adc_device *device, rt_int8_t channel, rt_bool_t enabled)
{
    nu_eadc_t psNuEadc = (nu_eadc_t)device;
    RT_ASSERT(device != RT_NULL);

    if (channel < 0 || channel >= DEF_EADC_MAX_CHANNEL_NUM)
        return -RT_EINVAL;

    if (enabled)
    {
        if (psNuEadc->chnmask == 0)
        {
            EADC_Open(psNuEadc->base, EADC_CTL_DIFFEN_SINGLE_END);
        }
        psNuEadc->chnmask |= (1U << channel);
    }
    else
    {
        psNuEadc->chnmask &= ~(1U << channel);

        if (psNuEadc->chnmask == 0)
        {
            EADC_Close(psNuEadc->base);
        }
    }

    return RT_EOK;
}

static rt_err_t nu_get_eadc_value(struct rt_adc_device *device, rt_int8_t channel, rt_uint32_t *value)
{
    nu_eadc_t psNuEadc = (nu_eadc_t)device;

    RT_ASSERT(device != RT_NULL);
    RT_ASSERT(value != RT_NULL);

    if (channel < 0 || channel >= DEF_EADC_MAX_CHANNEL_NUM)
    {
        *value = 0xFFFFFFFFU;
        return -RT_EINVAL;
    }

    if ((psNuEadc->chnmask & (1U << channel)) == 0)
    {
        *value = 0xFFFFFFFFU;
        return -RT_EBUSY;
    }

    EADC_ConfigSampleModule(psNuEadc->base, 0, EADC_SOFTWARE_TRIGGER, (uint32_t)channel);
    EADC_CLR_INT_FLAG(psNuEadc->base, EADC_STATUS2_ADIF0_Msk);
    EADC_ENABLE_INT(psNuEadc->base, BIT0);
    EADC_ENABLE_SAMPLE_MODULE_INT(psNuEadc->base, 0, BIT0);
    EADC_START_CONV(psNuEadc->base, BIT0);

    while (EADC_GET_INT_FLAG(psNuEadc->base, BIT0) == 0);

    *value = EADC_GET_CONV_DATA(psNuEadc->base, 0);

    return RT_EOK;
}

int rt_hw_eadc_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    for (i = (EADC_START + 1); i < EADC_CNT; i++)
    {
        CLK_EnableModuleClock(nu_eadc_arr[i].modid);
        SYS_ResetModule(nu_eadc_arr[i].rstidx);

        ret = rt_hw_adc_register(&nu_eadc_arr[i].parent, nu_eadc_arr[i].name, &nu_adc_ops, &nu_eadc_arr[i]);
        RT_ASSERT(ret == RT_EOK);
    }

    return (int)ret;
}
INIT_BOARD_EXPORT(rt_hw_eadc_init);

#endif /* defined(BSP_USING_EADC) */
