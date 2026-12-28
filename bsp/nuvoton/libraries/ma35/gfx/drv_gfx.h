/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __DRV_GFX_H__
#define __DRV_GFX_H__

#include <rtthread.h>
#include "libgfx.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NU_GFX_DEV_NAME             "gfx"

#define NU_GFX_CTRL_GET_INFO        0x01
#define NU_GFX_CTRL_RESET_IRQ_STAT  0x02
#define NU_GFX_CTRL_GET_IRQ_STAT    0x03
#define NU_GFX_CTRL_WAIT_IDLE       0x04
#define NU_GFX_CTRL_DRAIN_IDLE      0x05
#define NU_GFX_CTRL_GET_HW_INFO     0x06

struct nu_gfx_hw_info
{
    rt_uint32_t chip_identity;
    rt_uint32_t chip_model;
    rt_uint32_t chip_rev;
    rt_uint32_t chip_date;
    rt_uint32_t chip_time;
    rt_uint32_t product_id;
    rt_uint32_t customer_id;
    rt_uint32_t eco_id;
    rt_uint32_t chip_features;
    rt_uint32_t minor_features0;
    rt_uint32_t minor_features1;
    rt_uint32_t minor_features2;
    rt_uint32_t minor_features3;
};

struct nu_gfx_info
{
    void       *pool_vaddr;
    rt_uint32_t pool_paddr;
    rt_uint32_t pool_size;
    rt_uint32_t chip_identity;
    rt_uint32_t chip_model;
    rt_uint32_t chip_rev;
    rt_uint32_t chip_date;
    rt_uint32_t chip_time;
    rt_uint32_t product_id;
    rt_uint32_t customer_id;
    rt_uint32_t eco_id;
    rt_uint32_t chip_features;
    rt_uint32_t minor_features0;
    rt_uint32_t minor_features1;
    rt_uint32_t minor_features2;
    rt_uint32_t minor_features3;
};

struct nu_gfx_irq_stat
{
    rt_uint32_t irq_count;
    rt_uint32_t last_intr_ack;
};

rt_bool_t nu_gfx_is_initialized(void);
rt_err_t nu_gfx_get_info(struct nu_gfx_info *info);
rt_err_t nu_gfx_get_hw_info(struct nu_gfx_hw_info *hw_info);
rt_err_t nu_gfx_reset_irq_stat(void);
rt_err_t nu_gfx_get_irq_stat(struct nu_gfx_irq_stat *stat);
rt_err_t nu_gfx_drain_gpu_idle(void);
rt_err_t nu_gfx_wait_gpu_idle(rt_uint32_t timeout_ms);
rt_err_t nu_gfx_lock_print(rt_uint32_t timeout_ms);
rt_err_t nu_gfx_unlock_print(void);

#ifdef __cplusplus
}
#endif

#endif /* __DRV_GFX_H__ */
