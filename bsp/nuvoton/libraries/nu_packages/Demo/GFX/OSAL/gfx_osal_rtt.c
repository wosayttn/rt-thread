/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_osal_rtt.h"

rt_err_t gfx_osal_rtt_init(void)
{
    rt_device_t gfx_dev;
    rt_err_t ret;

    if (!nu_gfx_is_initialized())
    {
        return -RT_ERROR;
    }

    gfx_dev = rt_device_find(NU_GFX_DEV_NAME);
    if (gfx_dev == RT_NULL)
    {
        return -RT_ENOSYS;
    }

    ret = rt_device_open(gfx_dev, RT_DEVICE_FLAG_RDWR);
    if (ret != RT_EOK)
    {
        return ret;
    }

    (void)rt_device_close(gfx_dev);
    return RT_EOK;
}

rt_err_t gfx_osal_rtt_lock_print(rt_uint32_t timeout_ms)
{
    return nu_gfx_lock_print(timeout_ms);
}

rt_err_t gfx_osal_rtt_unlock_print(void)
{
    return nu_gfx_unlock_print();
}

rt_err_t gfx_osal_rtt_drain_gpu_sync(void)
{
    return nu_gfx_drain_gpu_idle();
}

rt_err_t gfx_osal_rtt_wait_gpu_sync(rt_uint32_t timeout_ms)
{
    return nu_gfx_wait_gpu_idle(timeout_ms);
}

rt_err_t gfx_osal_rtt_wait_vsync(rt_device_t lcd_dev, rt_uint32_t timeout_ms)
{
    RT_UNUSED(timeout_ms);

    if (lcd_dev == RT_NULL)
    {
        return RT_EOK;
    }

    return rt_device_control(lcd_dev, RTGRAPHIC_CTRL_WAIT_VSYNC, (void *)1);
}
