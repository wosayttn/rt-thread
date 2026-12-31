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
        rt_kprintf("Usage: nu_nvtmedia_playfile <path>\n");
        rt_kprintf("  Example: nu_nvtmedia_playfile /sd1/video.mp4\n");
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
MSH_CMD_EXPORT_ALIAS(nvtmedia_playfile, nu_nvtmedia_playfile, play .mp4/.avi file: nu_nvtmedia_playfile <path>);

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
        rt_kprintf("Usage: nu_nvtmedia_seek <ms>\n");
        rt_kprintf("  Example: nu_nvtmedia_seek 15000\n");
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
MSH_CMD_EXPORT_ALIAS(nvtmedia_seek, nu_nvtmedia_seek, seek playback position: nu_nvtmedia_seek <ms>);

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
        rt_kprintf("Usage: nu_nvtmedia_volume <0..99>\n");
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
MSH_CMD_EXPORT_ALIAS(nvtmedia_volume, nu_nvtmedia_volume, set audio volume: nu_nvtmedia_volume <0..99>);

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
MSH_CMD_EXPORT_ALIAS(nvtmedia_auto_play, nu_nvtmedia_auto_play, loop all media files in dir: nu_nvtmedia_auto_play [dir]);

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

#endif /* defined(NU_PKG_USING_NVTMEDIA) && defined(NU_PKG_USING_NVTMEDIA_PLAYER) */
