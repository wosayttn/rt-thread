/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __GFX_OSAL_RTT_H__
#define __GFX_OSAL_RTT_H__

#include <rtthread.h>
#include <rtdevice.h>
#include "drv_gfx.h"
#include "libgfx.h"

#ifdef __cplusplus
extern "C" {
#endif

rt_err_t gfx_osal_rtt_init(void);
rt_err_t gfx_osal_rtt_lock_print(rt_uint32_t timeout_ms);
rt_err_t gfx_osal_rtt_unlock_print(void);
rt_err_t gfx_osal_rtt_drain_gpu_sync(void);
rt_err_t gfx_osal_rtt_wait_gpu_sync(rt_uint32_t timeout_ms);
rt_err_t gfx_osal_rtt_wait_vsync(rt_device_t lcd_dev, rt_uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* __GFX_OSAL_RTT_H__ */
