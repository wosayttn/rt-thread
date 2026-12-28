/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_DISPLIB)

#include "displib_helper.h"

#undef LOG_TAG
#define LOG_TAG                 "disp.conv"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define DISPLIB_RST_DELAY_MS    (100U)

static void displib_pin_set_rst_cb(void *user_ctx, bool asserted)
{
    S_DISPLIB_CTX *ctx = (S_DISPLIB_CTX *)user_ctx;
    rt_ssize_t level;

    if ((ctx == RT_NULL) || (ctx->RstPinIdx < 0))
    {
        return;
    }

    rt_pin_mode(ctx->RstPinIdx, PIN_MODE_OUTPUT);
    if (asserted)
    {
        level = ctx->bRstActLow ? PIN_LOW : PIN_HIGH;
    }
    else
    {
        level = ctx->bRstActLow ? PIN_HIGH : PIN_LOW;
    }
    rt_pin_write(ctx->RstPinIdx, level);
}

void displib_hw_reset(S_DISPLIB_CTX *psDispCtx)
{
    if ((psDispCtx == RT_NULL) || (psDispCtx->RstPinIdx < 0))
    {
        return;
    }

    displib_pin_set_rst_cb(psDispCtx, true);
    rt_thread_mdelay(DISPLIB_RST_DELAY_MS);
    displib_pin_set_rst_cb(psDispCtx, false);
    rt_thread_mdelay(DISPLIB_RST_DELAY_MS);
}

static void displib_hw_reset_cb(void *user_ctx)
{
    displib_hw_reset((S_DISPLIB_CTX *)user_ctx);
}

rt_err_t displib_set_dev_addr(S_DISPLIB_CTX *psDispCtx, rt_uint16_t u16Addr)
{
    if (psDispCtx == RT_NULL)
    {
        return -RT_EINVAL;
    }

    psDispCtx->u16DevAddr = u16Addr;
    return RT_EOK;
}

rt_err_t displib_i2c_write_reg(S_DISPLIB_CTX *psDispCtx,
                               rt_uint16_t u16Addr7Bit,
                               rt_uint8_t u8Reg,
                               rt_uint8_t u8Val)
{
    struct rt_i2c_msg msg;
    rt_uint8_t buf[2];

    if ((psDispCtx == RT_NULL) || (psDispCtx->psI2CBus == RT_NULL))
    {
        return -RT_EINVAL;
    }

    buf[0] = u8Reg;
    buf[1] = u8Val;

    msg.addr  = u16Addr7Bit;
    msg.flags = RT_I2C_WR;
    msg.buf   = buf;
    msg.len   = sizeof(buf);

    if (rt_i2c_transfer(psDispCtx->psI2CBus, &msg, 1) == 1)
    {
        return RT_EOK;
    }

    return -RT_EIO;
}

rt_err_t displib_i2c_read_reg(S_DISPLIB_CTX *psDispCtx,
                              rt_uint16_t u16Addr7Bit,
                              rt_uint8_t u8Reg,
                              rt_uint8_t *pu8Val)
{
    struct rt_i2c_msg msgs[2];
    rt_uint8_t reg_addr = u8Reg;
    rt_uint8_t data     = 0xFFU;

    if ((psDispCtx == RT_NULL) || (psDispCtx->psI2CBus == RT_NULL) || (pu8Val == RT_NULL))
    {
        return -RT_EINVAL;
    }

    msgs[0].addr  = u16Addr7Bit;
    msgs[0].flags = RT_I2C_WR;
    msgs[0].buf   = &reg_addr;
    msgs[0].len   = 1U;

    msgs[1].addr  = u16Addr7Bit;
    msgs[1].flags = RT_I2C_RD;
    msgs[1].buf   = &data;
    msgs[1].len   = 1U;

    /* Prefer single 2-message repeated-start read, with split-transfer fallback */
    if (rt_i2c_transfer(psDispCtx->psI2CBus, msgs, 2) == 2)
    {
        *pu8Val = data;
        return RT_EOK;
    }

    if ((rt_i2c_transfer(psDispCtx->psI2CBus, &msgs[0], 1) == 1) &&
        (rt_i2c_transfer(psDispCtx->psI2CBus, &msgs[1], 1) == 1))
    {
        *pu8Val = data;
        return RT_EOK;
    }

    return -RT_EIO;
}

static int displib_conv_i2c_write_cb(void *user_ctx, uint16_t addr_7bit, uint8_t reg, uint8_t val)
{
    rt_err_t ret = displib_i2c_write_reg((S_DISPLIB_CTX *)user_ctx, addr_7bit, reg, val);
    return (ret == RT_EOK) ? 0 : -1;
}

static int displib_conv_i2c_read_cb(void *user_ctx, uint16_t addr_7bit, uint8_t reg, uint8_t *val)
{
    rt_err_t ret = displib_i2c_read_reg((S_DISPLIB_CTX *)user_ctx, addr_7bit, reg, val);
    return (ret == RT_EOK) ? 0 : -1;
}

static void displib_conv_delay_ms_cb(void *user_ctx, uint32_t ms)
{
    RT_UNUSED(user_ctx);
    rt_thread_mdelay((rt_int32_t)ms);
}

static void displib_conv_log_puts_cb(void *user_ctx, int level, const char *tag, const char *msg)
{
    RT_UNUSED(user_ctx);

    if (msg == RT_NULL)
    {
        return;
    }

    switch ((disp_conv_log_level_t)level)
    {
    case DISP_CONV_LOG_ERROR:
        LOG_E("[%s] %s", (tag != RT_NULL) ? tag : "conv", msg);
        break;

    case DISP_CONV_LOG_WARN:
        LOG_W("[%s] %s", (tag != RT_NULL) ? tag : "conv", msg);
        break;

    case DISP_CONV_LOG_INFO:
        LOG_I("[%s] %s", (tag != RT_NULL) ? tag : "conv", msg);
        break;

    case DISP_CONV_LOG_DEBUG:
    default:
        LOG_D("[%s] %s", (tag != RT_NULL) ? tag : "conv", msg);
        break;
    }
}

static const disp_conv_ops_t s_displib_conv_ops =
{
    .i2c_write   = displib_conv_i2c_write_cb,
    .i2c_read    = displib_conv_i2c_read_cb,
    .hw_reset    = displib_hw_reset_cb,
    .pin_set_rst = displib_pin_set_rst_cb,
    .delay_ms    = displib_conv_delay_ms_cb,
    .log_puts    = displib_conv_log_puts_cb,
};

const disp_conv_ops_t *displib_get_conv_ops(void)
{
    return &s_displib_conv_ops;
}

rt_err_t displib_init(S_DISPLIB_CTX *psDispCtx)
{
    struct rt_i2c_bus_device *bus;

    if ((psDispCtx == RT_NULL) || (psDispCtx->szI2CBusName == RT_NULL))
    {
        return -RT_EINVAL;
    }

    bus = rt_i2c_bus_device_find(psDispCtx->szI2CBusName);
    if (bus == RT_NULL)
    {
        LOG_E("Cannot find I2C bus device '%s'", psDispCtx->szI2CBusName);
        return -RT_ENOSYS;
    }

    psDispCtx->psI2CBus = bus;
    return RT_EOK;
}

rt_err_t displib_fini(S_DISPLIB_CTX *psDispCtx)
{
    if (psDispCtx == RT_NULL)
    {
        return -RT_EINVAL;
    }

    psDispCtx->psI2CBus = RT_NULL;
    return RT_EOK;
}

#endif /* defined(NU_PKG_USING_DISPLIB) */
