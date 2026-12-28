/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NM_RENDER_RTT_H__
#define __NM_RENDER_RTT_H__

#include <rtthread.h>
#include "nm_player_app.h"

#ifdef __cplusplus
extern "C" {
#endif

rt_err_t nm_render_rtt_register(void);
const struct nm_render_ops *nm_render_rtt_get_ops(void);
rt_uint32_t nm_render_rtt_get_lcd_flushes(void);
rt_uint32_t nm_render_rtt_get_audio_writes(void);

#ifdef __cplusplus
}
#endif

#endif /* __NM_RENDER_RTT_H__ */
