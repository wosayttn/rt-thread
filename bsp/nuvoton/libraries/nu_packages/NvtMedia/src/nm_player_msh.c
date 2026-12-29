/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_NVTMEDIA) && defined(NU_PKG_USING_NVTMEDIA_PLAYER)

#include <rtthread.h>
#include <stdlib.h>

#include "NVTMedia.h"
#include "nm_osal_rtt.h"
#include "nm_player_app.h"
#include "nm_render_rtt.h"
#include "vde_lib.h"

#undef LOG_TAG
#define LOG_TAG                 "nm.msh"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define NM_DEMO_DEFAULT_PATH    "/nfi/demo.mp4"
#define NM_DEMO_POLL_MS         25U
#define NM_DEMO_MIN_TIMEOUT_MS  15000U

static const char *const s_demo_candidate_paths[] =
{
    "/nfi/demo.mp4",
    "/nand/demo.mp4",
    "/sd0/demo.mp4",
    "/sd1/demo.mp4",
    "/sf/demo.mp4",
};

static const char *nm_resolve_default_demo_path(void)
{
    rt_size_t i;

    for (i = 0U; i < (sizeof(s_demo_candidate_paths) / sizeof(s_demo_candidate_paths[0])); i++)
    {
        uint64_t fsize = 0ULL;
        bool is_dir    = false;

        if ((nm_osal_file_stat(s_demo_candidate_paths[i], &fsize, &is_dir) == 0) &&
            (!is_dir) && (fsize > 0ULL))
        {
            return s_demo_candidate_paths[i];
        }
    }

    return NM_DEMO_DEFAULT_PATH;
}

static rt_bool_t s_player_ready = RT_FALSE;

static rt_err_t nm_msh_ensure_ready(void)
{
    rt_err_t ret;

    if (s_player_ready)
    {
        return RT_EOK;
    }

    ret = nm_osal_rtt_init();
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = nm_render_rtt_register();
    if (ret != RT_EOK)
    {
        return ret;
    }

    s_player_ready = RT_TRUE;
    return RT_EOK;
}

static int nvtmedia_playfile(int argc, char **argv)
{
    rt_int32_t rc;

    if (argc != 2)
    {
        rt_kprintf("Usage: nvtmedia_playfile <path>\n");
        return -1;
    }

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        return -1;
    }

    (void)nm_player_auto_stop();
    rc = nm_player_playfile(argv[1]);
    if (rc != 0)
    {
        rt_kprintf("Failed to play '%s' (err=%d)\n", argv[1], rc);
        return -1;
    }

    return 0;
}
MSH_CMD_EXPORT_ALIAS(nvtmedia_playfile, nu_nvtmedia_playfile, play specified .mp4 or .avi file);

static int nvtmedia_pause(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        return -1;
    }

    return nm_player_pause();
}
MSH_CMD_EXPORT_ALIAS(nvtmedia_pause, nu_nvtmedia_pause, pause media playback);

static int nvtmedia_play(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        return -1;
    }

    return nm_player_play();
}
MSH_CMD_EXPORT_ALIAS(nvtmedia_play, nu_nvtmedia_play, start or resume media playback);

static int nvtmedia_seek(int argc, char **argv)
{
    rt_uint32_t seek_ms;
    rt_int32_t rc;

    if (argc != 2)
    {
        rt_kprintf("Usage: nvtmedia_seek <ms>\n");
        return -1;
    }

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        return -1;
    }

    seek_ms = (rt_uint32_t)strtoul(argv[1], RT_NULL, 10);
    rc      = nm_player_seek((uint32_t)seek_ms);
    if (rc != 0)
    {
        rt_kprintf("Seek to %u ms failed (%d)\n", (unsigned int)seek_ms, (int)rc);
        return -1;
    }

    return 0;
}
MSH_CMD_EXPORT_ALIAS(nvtmedia_seek, nu_nvtmedia_seek, seek playback position in ms);

static int nvtmedia_status(int argc, char **argv)
{
    struct nm_player_stats stats;
    E_NM_PLAY_STATUS st;
    const char *st_str = "IDLE";

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        return -1;
    }

    st = nm_player_status();
    nm_player_get_stats(&stats);

    switch (st)
    {
    case eNM_PLAY_STATUS_PAUSE:   st_str = "PAUSED";  break;
    case eNM_PLAY_STATUS_PLAYING: st_str = "PLAYING"; break;
    case eNM_PLAY_STATUS_EOM:     st_str = "EOM";     break;
    case eNM_PLAY_STATUS_ERROR:
    default:                      st_str = "STOPPED"; break;
    }

    rt_kprintf("Status: %s | pos=%llu/%u ms | vframes=%u | aframes=%u\n",
               st_str,
               (unsigned long long)stats.cur_time_ms,
               (unsigned int)stats.duration_ms,
               (unsigned int)stats.video_frames_flushed,
               (unsigned int)stats.audio_frames_flushed);
    return 0;
}
MSH_CMD_EXPORT_ALIAS(nvtmedia_status, nu_nvtmedia_status, show current player status);

static int nvtmedia_stop(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        return -1;
    }

    return nm_player_stop();
}
MSH_CMD_EXPORT_ALIAS(nvtmedia_stop, nu_nvtmedia_stop, stop media playback);

static int nvtmedia_volume(int argc, char **argv)
{
    rt_int32_t vol;

    if (argc != 2)
    {
        rt_kprintf("Usage: nvtmedia_volume <0..99>\n");
        return -1;
    }

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        return -1;
    }

    vol = (rt_int32_t)atoi(argv[1]);
    if (nm_player_set_volume((int)vol) != 0)
    {
        rt_kprintf("Invalid volume %d (expected 0..99)\n", (int)vol);
        return -1;
    }

    return 0;
}
MSH_CMD_EXPORT_ALIAS(nvtmedia_volume, nu_nvtmedia_volume, set audio volume 0..99);

static int nvtmedia_auto_play(int argc, char **argv)
{
    const char *dir_path = (argc >= 2) ? argv[1] : RT_NULL;

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        return -1;
    }

    if (nm_player_auto_play(dir_path) != 0)
    {
        rt_kprintf("Failed to start auto-play on '%s'\n",
                   (dir_path != RT_NULL) ? dir_path : "/");
        return -1;
    }

    return 0;
}
MSH_CMD_EXPORT_ALIAS(nvtmedia_auto_play, nu_nvtmedia_auto_play, loop all media files in directory);

static int nvtmedia_auto_stop(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        return -1;
    }

    return nm_player_auto_stop();
}
MSH_CMD_EXPORT_ALIAS(nvtmedia_auto_stop, nu_nvtmedia_auto_stop, stop directory auto-play worker);

/* -------------------------------------------------------------------------- */
/* Automated MP4 (H.264 + AAC-LC) Verification Command (`mp4_demo`)           */
/* -------------------------------------------------------------------------- */

static rt_err_t mp4_demo_exercise_controls(void)
{
    rt_uint32_t waited = 0U;

    while (waited < 2000U)
    {
        struct nm_player_stats st;

        nm_player_get_stats(&st);
        if ((st.video_frames_flushed >= 2U) && (st.audio_frames_flushed >= 2U))
        {
            break;
        }
        if (nm_player_status() == eNM_PLAY_STATUS_EOM)
        {
            break;
        }
        rt_thread_mdelay(NM_DEMO_POLL_MS);
        waited += NM_DEMO_POLL_MS;
    }

    if (nm_player_pause() != 0)
    {
        LOG_E("mp4_demo: pause failed");
        return -RT_ERROR;
    }

    if (nm_player_status() != eNM_PLAY_STATUS_PAUSE)
    {
        LOG_E("mp4_demo: expected PAUSE status after nm_player_pause()");
        return -RT_ERROR;
    }

    if (nm_player_seek(0U) != 0)
    {
        LOG_E("mp4_demo: seek(0) failed");
        return -RT_ERROR;
    }

    if (nm_player_play() != 0)
    {
        LOG_E("mp4_demo: resume play failed");
        return -RT_ERROR;
    }

    return RT_EOK;
}

static rt_err_t mp4_demo_wait_eom(rt_uint32_t timeout_ms)
{
    rt_uint32_t elapsed = 0U;

    while (elapsed < timeout_ms)
    {
        E_NM_PLAY_STATUS st = nm_player_status();

        if (st == eNM_PLAY_STATUS_EOM)
        {
            return RT_EOK;
        }
        if (st == eNM_PLAY_STATUS_ERROR)
        {
            LOG_E("mp4_demo: player entered ERROR state");
            return -RT_ERROR;
        }

        rt_thread_mdelay(NM_DEMO_POLL_MS);
        elapsed += NM_DEMO_POLL_MS;
    }

    LOG_E("mp4_demo: timeout waiting for EOM (%u ms)", (unsigned int)timeout_ms);
    return -RT_ETIMEOUT;
}

static rt_err_t mp4_demo_run_one_loop(const char *path,
                                      rt_int32_t loop_idx,
                                      rt_int32_t total_loops,
                                      struct nm_player_stats *out_stats)
{
    struct nm_player_stats stats;
    rt_uint32_t timeout_ms;
    rt_int32_t rc;

    rc = nm_player_playfile(path);
    if (rc != 0)
    {
        LOG_E("[Loop %d/%d] nm_player_playfile('%s') failed: %d",
              (int)loop_idx, (int)total_loops, path, (int)rc);
        return -RT_ERROR;
    }

    nm_player_get_stats(&stats);
    timeout_ms = (stats.duration_ms * 4U) + 5000U;
    if (timeout_ms < NM_DEMO_MIN_TIMEOUT_MS)
    {
        timeout_ms = NM_DEMO_MIN_TIMEOUT_MS;
    }

    if (loop_idx == 1)
    {
        if (mp4_demo_exercise_controls() != RT_EOK)
        {
            (void)nm_player_stop();
            return -RT_ERROR;
        }
    }

    if (mp4_demo_wait_eom(timeout_ms) != RT_EOK)
    {
        (void)nm_player_stop();
        return -RT_ERROR;
    }

    nm_player_get_stats(&stats);
    (void)nm_player_stop();

    if ((stats.video_chunks > 0U) &&
        ((stats.video_frames_flushed == 0U) || (stats.video_bytes_flushed == 0ULL)))
    {
        LOG_E("[Loop %d/%d] zero video frames flushed", (int)loop_idx, (int)total_loops);
        return -RT_ERROR;
    }

    if ((stats.audio_chunks > 0U) &&
        ((stats.audio_frames_flushed == 0U) ||
         (stats.audio_bytes_flushed == 0ULL) ||
         (stats.audio_pcm_abs_energy == 0ULL)))
    {
        LOG_E("[Loop %d/%d] audio check failed (frames=%u, bytes=%llu, energy=%llu)",
              (int)loop_idx, (int)total_loops,
              (unsigned int)stats.audio_frames_flushed,
              (unsigned long long)stats.audio_bytes_flushed,
              (unsigned long long)stats.audio_pcm_abs_energy);
        return -RT_ERROR;
    }

    LOG_I("[Loop %d/%d] OK: %ux%u vframes=%u (%u lcd) | %uHz/%uch aframes=%u (%u snd) pcm_energy=%llu",
          (int)loop_idx, (int)total_loops,
          (unsigned int)stats.video_width, (unsigned int)stats.video_height,
          (unsigned int)stats.video_frames_flushed,
          (unsigned int)nm_render_rtt_get_lcd_flushes(),
          (unsigned int)stats.audio_sample_rate, (unsigned int)stats.audio_channels,
          (unsigned int)stats.audio_frames_flushed,
          (unsigned int)nm_render_rtt_get_audio_writes(),
          (unsigned long long)stats.audio_pcm_abs_energy);

    *out_stats = stats;
    return RT_EOK;
}

static int mp4_demo(int argc, char **argv)
{
    rt_int32_t loops        = (argc >= 2) ? (rt_int32_t)atoi(argv[1]) : 1;
    const char *path        = (argc >= 3) ? argv[2] : RT_NULL;
    uint32_t pool_base      = 0U;
    uint32_t pool_after     = 0U;
    uint32_t pool_total     = 0U;
    rt_uint32_t pool_leaked = 0U;
    rt_uint32_t total_vfrm  = 0U;
    rt_uint64_t total_vbyte = 0ULL;
    rt_uint32_t total_afrm  = 0U;
    rt_uint64_t total_abyte = 0ULL;
    rt_uint64_t total_energ = 0ULL;
    rt_uint32_t errors      = 0U;
    rt_int32_t i;

    if (loops <= 0)
    {
        loops = 1;
    }

    if (nm_msh_ensure_ready() != RT_EOK)
    {
        rt_kprintf("[MP4 PLAYER FAIL] OSAL/Render init failed\n");
        return -1;
    }

    if (path == RT_NULL)
    {
        path = nm_resolve_default_demo_path();
    }

    (void)nm_player_auto_stop();
    (void)vde_get_pool_stats(&pool_base, &pool_total);

    for (i = 1; i <= loops; i++)
    {
        struct nm_player_stats loop_stats;

        if (mp4_demo_run_one_loop(path, i, loops, &loop_stats) != RT_EOK)
        {
            errors++;
            break;
        }

        total_vfrm  += loop_stats.video_frames_flushed;
        total_vbyte += loop_stats.video_bytes_flushed;
        total_afrm  += loop_stats.audio_frames_flushed;
        total_abyte += loop_stats.audio_bytes_flushed;
        total_energ += loop_stats.audio_pcm_abs_energy;
    }

    (void)vde_get_pool_stats(&pool_after, &pool_total);
    pool_leaked = (pool_after > pool_base) ? (pool_after - pool_base) : 0U;
    if (pool_leaked != 0U)
    {
        LOG_E("VDE pool leak detected: %u bytes (before=%u, after=%u)",
              (unsigned int)pool_leaked, (unsigned int)pool_base, (unsigned int)pool_after);
        errors++;
    }

    if (errors == 0U)
    {
        rt_kprintf("[MP4 PLAYER PASS] file=%s loops=%d vframes=%u vbytes=%llu aframes=%u abytes=%llu pcm_energy=%llu vde_leak=%u/%u\n",
                   path,
                   (int)loops,
                   (unsigned int)total_vfrm,
                   (unsigned long long)total_vbyte,
                   (unsigned int)total_afrm,
                   (unsigned long long)total_abyte,
                   (unsigned long long)total_energ,
                   (unsigned int)pool_leaked,
                   (unsigned int)pool_total);
        return 0;
    }

    rt_kprintf("[MP4 PLAYER FAIL] file=%s errors=%u vde_leak=%u\n",
               path, (unsigned int)errors, (unsigned int)pool_leaked);
    return -1;
}
MSH_CMD_EXPORT_ALIAS(mp4_demo, nu_mp4_demo, automated MP4 H.264+AAC verification: nu_mp4_demo [loops] [path]);

#endif /* defined(NU_PKG_USING_NVTMEDIA) && defined(NU_PKG_USING_NVTMEDIA_PLAYER) */
