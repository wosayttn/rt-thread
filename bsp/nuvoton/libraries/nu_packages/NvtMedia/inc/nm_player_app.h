/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NM_PLAYER_APP_H__
#define __NM_PLAYER_APP_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "NVTMedia.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NM_PLAYLIST_MAX_FILES   128U

struct nm_render_ops
{
    int (*init)(uint32_t audio_sample_rate,
                uint32_t audio_channels,
                S_NM_VIDEO_CTX *flush_video_ctx);
    void (*final)(void);
    void (*video_flush)(S_NM_VIDEO_CTX *video_ctx);
    void (*audio_flush)(S_NM_AUDIO_CTX *audio_ctx);
    int (*set_volume)(int volume);
};

struct nm_player_stats
{
    uint32_t            video_frames_flushed;
    uint64_t            video_bytes_flushed;
    uint32_t            audio_frames_flushed;
    uint64_t            audio_bytes_flushed;
    uint64_t            audio_pcm_abs_energy;
    uint64_t            cur_time_ms;
    uint32_t            duration_ms;
    uint32_t            video_chunks;
    uint32_t            audio_chunks;
    uint32_t            video_width;
    uint32_t            video_height;
    uint32_t            audio_sample_rate;
    uint32_t            audio_channels;
    E_NM_CTX_VIDEO_TYPE video_type;
    E_NM_CTX_AUDIO_TYPE audio_type;
};

int nm_player_app_init(void);
int nm_player_register_render(const struct nm_render_ops *ops);

int nm_player_start(const char *file_path);
int nm_player_play(void);
int nm_player_playfile(const char *file_path);
int nm_player_pause(void);
int nm_player_seek(uint32_t seek_ms);
int nm_player_stop(void);
E_NM_PLAY_STATUS nm_player_status(void);
int nm_player_set_volume(int volume);
void nm_player_get_stats(struct nm_player_stats *out_stats);

int nm_player_auto_play(const char *dir_path);
int nm_player_auto_stop(void);
bool nm_player_is_auto_playing(void);

#ifdef __cplusplus
}
#endif

#endif /* __NM_PLAYER_APP_H__ */
