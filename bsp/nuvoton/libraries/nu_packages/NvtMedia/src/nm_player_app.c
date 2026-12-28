/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "NVTMedia.h"
#include "nm_player_app.h"
#include "re.h"

#define NM_ENGINE_BLOCKING          true
#define NM_AUTO_PLAYER_STACK_SIZE   32768U
#define NM_DEFAULT_MEDIA_DIR        "/"

struct nm_playlist
{
    uint32_t count;
    char    *paths[NM_PLAYLIST_MAX_FILES];
};

struct nm_player_ctx
{
    HPLAY                         handle;
    bool                          opened;
    bool                          render_ready;
    S_NM_PLAY_IF                  play_if;
    S_NM_PLAY_CONTEXT             play_ctx;
    S_NM_PLAY_INFO                play_info;
    void                         *open_res;
    volatile uint32_t             video_frames;
    volatile uint64_t             video_bytes;
    volatile uint32_t             audio_frames;
    volatile uint64_t             audio_bytes;
    volatile uint64_t             audio_energy;
    volatile uint64_t             cur_time_ms;
};

static const struct nm_render_ops *s_render_ops = NULL;

static struct nm_player_ctx s_player =
{
    .handle       = eNM_INVALID_HANDLE,
    .opened       = false,
    .render_ready = false,
    .open_res     = NULL,
};

static void         *s_player_lock  = NULL;
static void         *s_auto_lock    = NULL;
static void         *s_auto_thread  = NULL;
static volatile bool s_auto_running = false;

static const char *const s_media_patterns[] =
{
    "\\.[aA][vV][iI]$",
    "\\.[mM][pP]4$",
};

static void nm_player_lock(void)
{
    if (s_player_lock != NULL)
    {
        (void)nm_osal_mutex_lock(s_player_lock, NM_WAIT_FOREVER);
    }
}

static void nm_player_unlock(void)
{
    if (s_player_lock != NULL)
    {
        nm_osal_mutex_unlock(s_player_lock);
    }
}

static void nm_auto_lock(void)
{
    if (s_auto_lock != NULL)
    {
        (void)nm_osal_mutex_lock(s_auto_lock, NM_WAIT_FOREVER);
    }
}

static void nm_auto_unlock(void)
{
    if (s_auto_lock != NULL)
    {
        nm_osal_mutex_unlock(s_auto_lock);
    }
}

int nm_player_app_init(void)
{
    nm_osal_global_lock();
    if (s_player_lock == NULL)
    {
        s_player_lock = nm_osal_mutex_create();
    }
    if (s_auto_lock == NULL)
    {
        s_auto_lock = nm_osal_mutex_create();
    }
    nm_osal_global_unlock();

    return ((s_player_lock != NULL) && (s_auto_lock != NULL)) ? 0 : -1;
}

static void nm_on_video_flush(S_NM_VIDEO_CTX *video_ctx)
{
    if (video_ctx == NULL)
    {
        return;
    }

    s_player.cur_time_ms = video_ctx->u64DataTime;
    s_player.video_frames++;
    s_player.video_bytes += (uint64_t)video_ctx->u32DataSize;

    if ((s_render_ops != NULL) && (s_render_ops->video_flush != NULL))
    {
        s_render_ops->video_flush(video_ctx);
    }
}

static void nm_on_audio_flush(S_NM_AUDIO_CTX *audio_ctx)
{
    if (audio_ctx == NULL)
    {
        return;
    }

    if (s_player.play_if.psVideoCodecIF == NULL)
    {
        s_player.cur_time_ms = audio_ctx->u64DataTime;
    }

    if ((audio_ctx->pu8DataBuf != NULL) && (audio_ctx->u32DataSize >= sizeof(int16_t)))
    {
        const int16_t *pcm = (const int16_t *)(const void *)audio_ctx->pu8DataBuf;
        size_t samples     = (size_t)audio_ctx->u32DataSize / sizeof(int16_t);
        uint64_t energy    = 0ULL;
        size_t i;

        for (i = 0U; i < samples; i++)
        {
            int32_t sample = (int32_t)pcm[i];
            energy += (uint64_t)((sample < 0) ? -sample : sample);
        }
        s_player.audio_energy += energy;
    }

    s_player.audio_frames++;
    s_player.audio_bytes += (uint64_t)audio_ctx->u32DataSize;

    if ((s_render_ops != NULL) && (s_render_ops->audio_flush != NULL))
    {
        s_render_ops->audio_flush(audio_ctx);
    }
}

int nm_player_register_render(const struct nm_render_ops *ops)
{
    if (ops == NULL)
    {
        return -1;
    }

    nm_player_lock();
    s_render_ops = ops;
    nm_player_unlock();
    return 0;
}

static int nm_player_stop_locked(void)
{
    HPLAY handle  = s_player.handle;
    void *open_res = s_player.open_res;

    s_player.handle   = eNM_INVALID_HANDLE;
    s_player.open_res = NULL;
    s_player.opened   = false;

    if ((handle != eNM_INVALID_HANDLE) || (open_res != NULL))
    {
        (void)NMPlay_Close(handle, &open_res);
    }

    if (s_player.render_ready && (s_render_ops != NULL) && (s_render_ops->final != NULL))
    {
        s_render_ops->final();
    }

    s_player.render_ready = false;
    return 0;
}

static int nm_player_start_locked(const char *file_path)
{
    E_NM_ERRNO nm_err;
    S_NM_VIDEO_CTX *flush_vid;

    if ((file_path == NULL) || (file_path[0] == '\0'))
    {
        return -(int)eNM_ERRNO_BAD_PARAM;
    }

    if (s_player.opened || (s_player.handle != eNM_INVALID_HANDLE) || (s_player.open_res != NULL))
    {
        (void)nm_player_stop_locked();
    }

    memset(&s_player.play_if, 0, sizeof(s_player.play_if));
    memset(&s_player.play_ctx, 0, sizeof(s_player.play_ctx));
    memset(&s_player.play_info, 0, sizeof(s_player.play_info));
    s_player.open_res     = NULL;
    s_player.handle       = eNM_INVALID_HANDLE;
    s_player.video_frames = 0U;
    s_player.video_bytes  = 0ULL;
    s_player.audio_frames = 0U;
    s_player.audio_bytes  = 0ULL;
    s_player.audio_energy = 0ULL;
    s_player.cur_time_ms  = 0ULL;

    nm_err = NMPlay_Open((char *)(uintptr_t)file_path,
                         &s_player.play_if,
                         &s_player.play_ctx,
                         &s_player.play_info,
                         &s_player.open_res);
    if (nm_err != eNM_ERRNO_NONE)
    {
        return -(int)nm_err;
    }
    s_player.opened = true;

    if (s_player.play_if.psVideoCodecIF != NULL)
    {
        s_player.play_if.pfnVideoFlush              = nm_on_video_flush;
        s_player.play_ctx.sFlushVideoCtx.eVideoType = eNM_CTX_VIDEO_NV12;
        s_player.play_ctx.sFlushVideoCtx.u32Width   = s_player.play_ctx.sMediaVideoCtx.u32Width;
        s_player.play_ctx.sFlushVideoCtx.u32Height  = s_player.play_ctx.sMediaVideoCtx.u32Height;
    }

    if (s_player.play_if.psAudioCodecIF != NULL)
    {
        s_player.play_if.pfnAudioFlush                    = nm_on_audio_flush;
        s_player.play_ctx.sFlushAudioCtx.eAudioType       = eNM_CTX_AUDIO_PCM_L16;
        s_player.play_ctx.sFlushAudioCtx.u32SampleRate    = s_player.play_ctx.sMediaAudioCtx.u32SampleRate;
        s_player.play_ctx.sFlushAudioCtx.u32Channel       = s_player.play_ctx.sMediaAudioCtx.u32Channel;
        s_player.play_ctx.sFlushAudioCtx.u32SamplePerBlock = s_player.play_ctx.sMediaAudioCtx.u32SamplePerBlock;
        s_player.play_ctx.sFlushAudioCtx.pvParamSet       = s_player.play_ctx.sMediaAudioCtx.pvParamSet;
    }

    flush_vid = (s_player.play_if.psVideoCodecIF != NULL)
                ? &s_player.play_ctx.sFlushVideoCtx
                : NULL;

    if ((s_render_ops != NULL) && (s_render_ops->init != NULL))
    {
        uint32_t aud_sr = (s_player.play_if.psAudioCodecIF != NULL)
                          ? s_player.play_ctx.sFlushAudioCtx.u32SampleRate
                          : 0U;
        uint32_t aud_ch = (s_player.play_if.psAudioCodecIF != NULL)
                          ? s_player.play_ctx.sFlushAudioCtx.u32Channel
                          : 0U;

        if (s_render_ops->init(aud_sr, aud_ch, flush_vid) != 0)
        {
            (void)nm_player_stop_locked();
            return -(int)eNM_ERRNO_IO;
        }
        s_player.render_ready = true;
    }

    return 0;
}

static int nm_player_play_locked(void)
{
    E_NM_ERRNO nm_err;

    if (!s_player.opened)
    {
        return -(int)eNM_ERRNO_NOT_READY;
    }

    if (s_player.handle == eNM_INVALID_HANDLE)
    {
        nm_err = NMPlay_Play(&s_player.handle,
                             &s_player.play_if,
                             &s_player.play_ctx,
                             NM_ENGINE_BLOCKING);
    }
    else
    {
        nm_err = NMPlay_Play(&s_player.handle, NULL, NULL, NM_ENGINE_BLOCKING);
    }

    if (nm_err != eNM_ERRNO_NONE)
    {
        (void)nm_player_stop_locked();
        return -(int)nm_err;
    }

    return 0;
}

int nm_player_start(const char *file_path)
{
    int rc;

    nm_player_lock();
    rc = nm_player_start_locked(file_path);
    nm_player_unlock();
    return rc;
}

int nm_player_play(void)
{
    int rc;

    nm_player_lock();
    rc = nm_player_play_locked();
    nm_player_unlock();
    return rc;
}

int nm_player_playfile(const char *file_path)
{
    int rc;

    nm_player_lock();
    (void)nm_player_stop_locked();
    rc = nm_player_start_locked(file_path);
    if (rc == 0)
    {
        rc = nm_player_play_locked();
    }
    nm_player_unlock();
    return rc;
}

int nm_player_pause(void)
{
    E_NM_ERRNO nm_err;
    int rc;

    nm_player_lock();
    if (s_player.handle == eNM_INVALID_HANDLE)
    {
        rc = -(int)eNM_ERRNO_NOT_READY;
    }
    else
    {
        nm_err = NMPlay_Pause(s_player.handle, NM_ENGINE_BLOCKING);
        rc     = (nm_err == eNM_ERRNO_NONE) ? 0 : -(int)nm_err;
    }
    nm_player_unlock();
    return rc;
}

int nm_player_seek(uint32_t seek_ms)
{
    E_NM_ERRNO nm_err;
    int rc;

    nm_player_lock();
    if (s_player.handle == eNM_INVALID_HANDLE)
    {
        rc = -(int)eNM_ERRNO_NOT_READY;
    }
    else
    {
        nm_err = NMPlay_Seek(s_player.handle,
                             seek_ms,
                             s_player.play_info.u32VideoChunks,
                             s_player.play_info.u32AudioChunks,
                             NM_ENGINE_BLOCKING);
        rc = (nm_err == eNM_ERRNO_NONE) ? 0 : -(int)nm_err;
    }
    nm_player_unlock();
    return rc;
}

int nm_player_stop(void)
{
    int rc;

    nm_player_lock();
    rc = nm_player_stop_locked();
    nm_player_unlock();
    return rc;
}

E_NM_PLAY_STATUS nm_player_status(void)
{
    E_NM_PLAY_STATUS st;

    nm_player_lock();
    if (s_player.handle == eNM_INVALID_HANDLE)
    {
        st = eNM_PLAY_STATUS_ERROR;
    }
    else
    {
        st = NMPlay_Status(s_player.handle);
    }
    nm_player_unlock();
    return st;
}

int nm_player_set_volume(int volume)
{
    int rc;

    if ((volume < 0) || (volume > 99))
    {
        return -1;
    }

    nm_player_lock();
    if ((s_render_ops == NULL) || (s_render_ops->set_volume == NULL))
    {
        rc = -1;
    }
    else
    {
        rc = s_render_ops->set_volume(volume);
    }
    nm_player_unlock();
    return rc;
}

void nm_player_get_stats(struct nm_player_stats *out_stats)
{
    if (out_stats == NULL)
    {
        return;
    }

    nm_player_lock();
    memset(out_stats, 0, sizeof(*out_stats));
    out_stats->video_frames_flushed = s_player.video_frames;
    out_stats->video_bytes_flushed  = s_player.video_bytes;
    out_stats->audio_frames_flushed = s_player.audio_frames;
    out_stats->audio_bytes_flushed  = s_player.audio_bytes;
    out_stats->audio_pcm_abs_energy = s_player.audio_energy;
    out_stats->cur_time_ms          = s_player.cur_time_ms;
    out_stats->duration_ms          = s_player.play_info.u32Duration;
    out_stats->video_chunks         = s_player.play_info.u32VideoChunks;
    out_stats->audio_chunks         = s_player.play_info.u32AudioChunks;
    out_stats->video_width          = s_player.play_ctx.sMediaVideoCtx.u32Width;
    out_stats->video_height         = s_player.play_ctx.sMediaVideoCtx.u32Height;
    out_stats->audio_sample_rate    = s_player.play_ctx.sMediaAudioCtx.u32SampleRate;
    out_stats->audio_channels       = s_player.play_ctx.sMediaAudioCtx.u32Channel;
    out_stats->video_type           = s_player.play_info.eVideoType;
    out_stats->audio_type           = s_player.play_info.eAudioType;
    nm_player_unlock();
}

/* -------------------------------------------------------------------------- */
/* Playlist & Auto-Play Worker                                                */
/* -------------------------------------------------------------------------- */

static bool nm_is_supported_media_name(const char *file_name)
{
    size_t i;

    for (i = 0U; i < (sizeof(s_media_patterns) / sizeof(s_media_patterns[0])); i++)
    {
        if (re_match(s_media_patterns[i], file_name) != -1)
        {
            return true;
        }
    }

    return false;
}

static char *nm_join_path(const char *dir_path, const char *file_name)
{
    size_t dir_len  = strlen(dir_path);
    size_t name_len = strlen(file_name);
    bool need_sep   = (dir_len > 0U) && (dir_path[dir_len - 1U] != '/');
    size_t total    = dir_len + (need_sep ? 1U : 0U) + name_len + 1U;
    char *out       = (char *)nm_malloc(total);

    if (out == NULL)
    {
        return NULL;
    }

    memcpy(out, dir_path, dir_len);
    if (need_sep)
    {
        out[dir_len++] = '/';
    }
    memcpy(out + dir_len, file_name, name_len + 1U);
    return out;
}

static int nm_playlist_scan(const char *dir_path, struct nm_playlist *list)
{
    void *dir_handle;
    char entry_name[256];

    memset(list, 0, sizeof(*list));

    dir_handle = nm_osal_dir_open(dir_path);
    if (dir_handle == NULL)
    {
        return -1;
    }

    while (nm_osal_dir_read(dir_handle, entry_name, sizeof(entry_name)) == 0)
    {
        if (!nm_is_supported_media_name(entry_name))
        {
            continue;
        }
        if (list->count >= NM_PLAYLIST_MAX_FILES)
        {
            break;
        }

        list->paths[list->count] = nm_join_path(dir_path, entry_name);
        if (list->paths[list->count] != NULL)
        {
            list->count++;
        }
    }

    (void)nm_osal_dir_close(dir_handle);
    return (int)list->count;
}

static void nm_playlist_free(struct nm_playlist *list)
{
    uint32_t i;

    for (i = 0U; i < list->count; i++)
    {
        nm_free(list->paths[i]);
        list->paths[i] = NULL;
    }
    list->count = 0U;
}

static void nm_auto_play_one_file(const char *file_path)
{
    NMLOG_INFO("Auto-playing: %s\n", file_path);

    if (nm_player_playfile(file_path) != 0)
    {
        return;
    }

    while (s_auto_running)
    {
        E_NM_PLAY_STATUS st = nm_player_status();

        if ((st == eNM_PLAY_STATUS_EOM) || (st == eNM_PLAY_STATUS_ERROR))
        {
            break;
        }
        nm_osal_sleep_ms(100U);
    }

    (void)nm_player_stop();
}

static void nm_auto_worker_entry(void *arg)
{
    char *dir_path = (char *)arg;
    struct nm_playlist list;
    uint32_t idx;

    if (nm_playlist_scan(dir_path, &list) <= 0)
    {
        NMLOG_WARNING("No .mp4/.avi media files found in %s\n", dir_path);
        nm_free(dir_path);
        s_auto_running = false;
        return;
    }

    while (s_auto_running)
    {
        for (idx = 0U; (idx < list.count) && s_auto_running; idx++)
        {
            nm_auto_play_one_file(list.paths[idx]);
        }
    }

    nm_playlist_free(&list);
    nm_free(dir_path);
}

int nm_player_auto_play(const char *dir_path)
{
    const char *target = ((dir_path != NULL) && (dir_path[0] != '\0'))
                         ? dir_path
                         : NM_DEFAULT_MEDIA_DIR;
    bool is_dir = false;
    uint64_t sz = 0ULL;
    char *dir_copy;

    nm_auto_lock();
    if (s_auto_thread != NULL)
    {
        if (s_auto_running)
        {
            nm_auto_unlock();
            return -1;
        }
        (void)nm_osal_thread_join(s_auto_thread);
        s_auto_thread = NULL;
    }

    if ((nm_osal_file_stat(target, &sz, &is_dir) != 0) || (!is_dir))
    {
        nm_auto_unlock();
        return -1;
    }

    dir_copy = NMUtil_strdup(target);
    if (dir_copy == NULL)
    {
        nm_auto_unlock();
        return -1;
    }

    s_auto_running = true;
    s_auto_thread  = nm_osal_thread_create("nm_auto",
                                           nm_auto_worker_entry,
                                           dir_copy,
                                           NM_AUTO_PLAYER_STACK_SIZE,
                                           NM_THREAD_PRIO_LOW);
    if (s_auto_thread == NULL)
    {
        s_auto_running = false;
        nm_free(dir_copy);
        nm_auto_unlock();
        return -1;
    }

    nm_auto_unlock();
    return 0;
}

int nm_player_auto_stop(void)
{
    nm_auto_lock();
    s_auto_running = false;
    if (s_auto_thread != NULL)
    {
        (void)nm_osal_thread_join(s_auto_thread);
        s_auto_thread = NULL;
    }
    nm_auto_unlock();

    (void)nm_player_stop();
    return 0;
}

bool nm_player_is_auto_playing(void)
{
    return s_auto_running;
}
