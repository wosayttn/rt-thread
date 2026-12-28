/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_DISPLIB)

#if defined(BSP_USING_DISP)
#include "NuMicro.h"
#include "drv_disp.h"
#endif
#include "displib.h"

#undef LOG_TAG
#define LOG_TAG                 "disp.conv"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

static S_DISPLIB_CTX s_disp_hal_ctx =
{
    .szI2CBusName = NU_PKG_USING_DISPLIB_I2C_DEVNAME,
    .RstPinIdx    = NU_PKG_USING_DISPLIB_RST_IDXNUM,
    .bRstActLow   = RT_TRUE,
    .psI2CBus     = RT_NULL,
    .u16DevAddr   = 0U,
    .user_data    = RT_NULL,
};

static disp_conv_ctx_t s_conv_ctx;
static rt_bool_t       s_conv_active = RT_FALSE;

static rt_err_t displib_select_chip(disp_conv_chip_t *pChip, const char **ppName)
{
#if defined(NU_PKG_USING_DISPLIB_LT8918)
    *pChip  = DISP_CONV_CHIP_LT8918;
    *ppName = "LT8918";
    return RT_EOK;
#elif defined(NU_PKG_USING_DISPLIB_LT8718)
    *pChip  = DISP_CONV_CHIP_LT8718;
    *ppName = "LT8718";
    return RT_EOK;
#elif defined(NU_PKG_USING_DISPLIB_LT8618)
    *pChip  = DISP_CONV_CHIP_LT8618;
    *ppName = "LT8618";
    return RT_EOK;
#else
    RT_UNUSED(pChip);
    RT_UNUSED(ppName);
    return -RT_ENOSYS;
#endif
}

static void displib_bind_lcd_timing(disp_conv_ctx_t *pConvCtx)
{
#if defined(BSP_USING_DISP)
    const DISP_LCD_TIMING *psLcdTiming = DISP_GetLCDTimingCtx();

    if (psLcdTiming != RT_NULL)
    {
        disp_conv_timing_t timing;

        timing.pixel_clk_hz  = psLcdTiming->u32PCF;
        timing.h_active      = (uint16_t)psLcdTiming->u32HA;
        timing.h_sync_len    = (uint16_t)psLcdTiming->u32HSL;
        timing.h_front_porch = (uint16_t)psLcdTiming->u32HFP;
        timing.h_back_porch  = (uint16_t)psLcdTiming->u32HBP;
        timing.v_active      = (uint16_t)psLcdTiming->u32VA;
        timing.v_sync_len    = (uint16_t)psLcdTiming->u32VSL;
        timing.v_front_porch = (uint16_t)psLcdTiming->u32VFP;
        timing.v_back_porch  = (uint16_t)psLcdTiming->u32VBP;

        (void)disp_conv_set_timing(pConvCtx, &timing);
    }
#else
    RT_UNUSED(pConvCtx);
#endif
}

int disp_converter_init(void)
{
    disp_conv_chip_t chip = DISP_CONV_CHIP_COUNT;
    const char *chip_name = "UNKNOWN";
    rt_err_t ret;
    int conv_rc;

    ret = displib_select_chip(&chip, &chip_name);
    if (ret != RT_EOK)
    {
        LOG_E("No DISP converter chip selected in Kconfig");
        return (int)ret;
    }

    if (s_conv_active)
    {
        (void)disp_converter_fini();
    }

    LOG_I("Initializing %s converter on %s (rst_pin=%ld)",
          chip_name,
          s_disp_hal_ctx.szI2CBusName,
          (long)s_disp_hal_ctx.RstPinIdx);

    ret = displib_init(&s_disp_hal_ctx);
    if (ret != RT_EOK)
    {
        return (int)ret;
    }

    conv_rc = disp_conv_open(&s_conv_ctx, chip, displib_get_conv_ops(), &s_disp_hal_ctx);
    if (conv_rc != DISP_CONV_OK)
    {
        LOG_E("disp_conv_open(%s) failed (%d)", chip_name, conv_rc);
        (void)displib_fini(&s_disp_hal_ctx);
        return conv_rc;
    }

    displib_bind_lcd_timing(&s_conv_ctx);

    conv_rc = disp_conv_init(&s_conv_ctx);
    if (conv_rc != DISP_CONV_OK)
    {
        LOG_E("%s initialization failed (%d); check daughter board & I2C bus '%s'",
              chip_name,
              conv_rc,
              s_disp_hal_ctx.szI2CBusName);
        (void)displib_fini(&s_disp_hal_ctx);
        return conv_rc;
    }

    s_conv_active = RT_TRUE;
    return 0;
}

int disp_converter_fini(void)
{
    disp_conv_chip_t chip = DISP_CONV_CHIP_COUNT;
    const char *chip_name = "UNKNOWN";
    int conv_rc = 0;

    if (displib_select_chip(&chip, &chip_name) != RT_EOK)
    {
        return (int)(-RT_ENOSYS);
    }

    LOG_I("Deinitializing %s converter", chip_name);

    if (s_conv_active)
    {
        conv_rc = disp_conv_deinit(&s_conv_ctx);
        s_conv_active = RT_FALSE;
    }

    (void)displib_fini(&s_disp_hal_ctx);

    return conv_rc;
}

#endif /* defined(NU_PKG_USING_DISPLIB) */
