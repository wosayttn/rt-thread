/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _RENDER_H_
#define _RENDER_H_

#include <rtthread.h>
#include <stddef.h>
#include <stdint.h>

rt_bool_t render_try_acquire_session(const char *owner);
void render_release_session(void);
const char *render_get_session_owner(void);

rt_err_t render_init(void);
rt_err_t render_fini(void);

void h264_nalu_received(uint8_t *data, size_t len);
void h264_stream_reset(void);
void audio_pcm16_play(int16_t *data, size_t len);

#endif /* _RENDER_H_ */
