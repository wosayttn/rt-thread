/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(NU_PKG_USING_NVTMEDIA)

#include "drv_common.h"
#if defined(BSP_USING_DISP)
#include "drv_disp.h"
#endif
#include "nm_render_rtt.h"

#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>
#include <string.h>

#undef LOG_TAG
#define LOG_TAG                 "nm.render"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define NM_SOUND_DEV_NAME       "sound0"
#define NM_LCD_DEV_NAME         "lcd"
#define NM_VIDEO_RING_SLOTS     12U
#define NM_DISP_FB_ALIGN        128U
#define NM_OFFSCREEN_ALIGN      128U
#define NM_DEFAULT_OFFSCREEN_W  480U
#define NM_DEFAULT_OFFSCREEN_H  272U
#define NM_DEFAULT_VOLUME       60
#define NM_VDISP_STACK_SIZE     4096U
#define NM_VDISP_PRIO           11U
#define NM_VDISP_SLICE          5U

#if !defined(RTGRAPHIC_PIXEL_FORMAT_NV12)
#define RTGRAPHIC_PIXEL_FORMAT_NV12 (RTGRAPHIC_PIXEL_FORMAT_RESERVED + 1)
#endif

static rt_device_t                   s_snd_dev        = RT_NULL;
static rt_device_t                   s_lcd_dev        = RT_NULL;
static void                         *s_video_ring_fb  = RT_NULL;
static void                         *s_offscreen_fb   = RT_NULL;
static struct rt_device_graphic_info s_gfx_info;
static rt_int32_t                    s_cur_volume     = NM_DEFAULT_VOLUME;
static volatile rt_uint32_t          s_lcd_flushes    = 0U;
static volatile rt_uint32_t          s_audio_writes   = 0U;
static rt_thread_t                   s_disp_thread    = RT_NULL;
static rt_sem_t                      s_disp_sem       = RT_NULL;
static rt_sem_t                      s_disp_done_sem  = RT_NULL;
static void *volatile                s_pending_fb     = RT_NULL;
static volatile rt_bool_t            s_disp_exit      = RT_FALSE;

static void nm_rtt_disp_worker_entry(void *param)
{
    RT_UNUSED(param);

    while (!s_disp_exit)
    {
        if (rt_sem_take(s_disp_sem, RT_WAITING_FOREVER) != RT_EOK)
        {
            continue;
        }

        while (!s_disp_exit)
        {
            rt_base_t level = rt_hw_interrupt_disable();
            void *fb        = s_pending_fb;
            s_pending_fb    = RT_NULL;
            rt_hw_interrupt_enable(level);

            if (fb == RT_NULL)
            {
                break;
            }

            if (s_lcd_dev != RT_NULL)
            {
                (void)rt_device_control(s_lcd_dev, RTGRAPHIC_CTRL_PAN_DISPLAY, fb);
            }
            s_lcd_flushes++;
        }
    }

    if (s_disp_done_sem != RT_NULL)
    {
        (void)rt_sem_release(s_disp_done_sem);
    }
}

static rt_err_t nm_rtt_disp_worker_start(void)
{
    rt_uint8_t prio = (NM_VDISP_PRIO < RT_THREAD_PRIORITY_MAX)
                      ? (rt_uint8_t)NM_VDISP_PRIO
                      : (rt_uint8_t)(RT_THREAD_PRIORITY_MAX - 2U);

    s_disp_exit  = RT_FALSE;
    s_pending_fb = RT_NULL;

    s_disp_sem = rt_sem_create("nm_dsem", 0, RT_IPC_FLAG_PRIO);
    if (s_disp_sem == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    s_disp_done_sem = rt_sem_create("nm_ddone", 0, RT_IPC_FLAG_PRIO);
    if (s_disp_done_sem == RT_NULL)
    {
        (void)rt_sem_delete(s_disp_sem);
        s_disp_sem = RT_NULL;
        return -RT_ENOMEM;
    }

    s_disp_thread = rt_thread_create("nm_vdisp",
                                     nm_rtt_disp_worker_entry,
                                     RT_NULL,
                                     NM_VDISP_STACK_SIZE,
                                     prio,
                                     NM_VDISP_SLICE);
    if (s_disp_thread == RT_NULL)
    {
        (void)rt_sem_delete(s_disp_done_sem);
        (void)rt_sem_delete(s_disp_sem);
        s_disp_done_sem = RT_NULL;
        s_disp_sem      = RT_NULL;
        return -RT_ENOMEM;
    }

    (void)rt_thread_startup(s_disp_thread);
    return RT_EOK;
}

static void nm_rtt_disp_worker_stop(void)
{
    if (s_disp_thread != RT_NULL)
    {
        rt_base_t level = rt_hw_interrupt_disable();
        s_disp_exit     = RT_TRUE;
        s_pending_fb    = RT_NULL;
        rt_hw_interrupt_enable(level);

        if (s_disp_sem != RT_NULL)
        {
            (void)rt_sem_release(s_disp_sem);
        }
        if (s_disp_done_sem != RT_NULL)
        {
            (void)rt_sem_take(s_disp_done_sem, RT_WAITING_FOREVER);
        }
        rt_thread_mdelay(2);
        s_disp_thread = RT_NULL;
    }

    if (s_disp_done_sem != RT_NULL)
    {
        (void)rt_sem_delete(s_disp_done_sem);
        s_disp_done_sem = RT_NULL;
    }
    if (s_disp_sem != RT_NULL)
    {
        (void)rt_sem_delete(s_disp_sem);
        s_disp_sem = RT_NULL;
    }

    s_disp_exit  = RT_FALSE;
    s_pending_fb = RT_NULL;
}

static void nm_rtt_fill_nv12_black_slot(rt_uint8_t *slot_base, rt_uint32_t width, rt_uint32_t height, rt_uint32_t slot_bytes)
{
    rt_uint32_t y_bytes = width * height;

    if ((slot_base == RT_NULL) || (y_bytes == 0U) || (slot_bytes < y_bytes))
    {
        return;
    }

    /* NV12 true black: Y = 0x00, interleaved Cb/Cr = 0x80 (neutral chroma) */
    rt_memset(slot_base, 0x00, y_bytes);
    if (slot_bytes > y_bytes)
    {
        rt_memset(slot_base + y_bytes, 0x80, slot_bytes - y_bytes);
    }
}

static void nm_rtt_clear_display_vram_black(void)
{
    rt_uint32_t slot_bytes;
    rt_uint32_t total_slots;
    rt_uint32_t i;

    if ((s_gfx_info.framebuffer == RT_NULL) ||
        (s_gfx_info.width == 0U) ||
        (s_gfx_info.height == 0U) ||
        (s_gfx_info.smem_len == 0U))
    {
        return;
    }

    slot_bytes  = (rt_uint32_t)s_gfx_info.width * (rt_uint32_t)s_gfx_info.height * 2U;
    total_slots = ((rt_uint32_t)s_gfx_info.smem_len >= slot_bytes)
                  ? ((rt_uint32_t)s_gfx_info.smem_len / slot_bytes)
                  : 0U;

    for (i = 0U; i < total_slots; i++)
    {
        nm_rtt_fill_nv12_black_slot((rt_uint8_t *)s_gfx_info.framebuffer + (i * slot_bytes),
                                    (rt_uint32_t)s_gfx_info.width,
                                    (rt_uint32_t)s_gfx_info.height,
                                    slot_bytes);
    }

#if defined(RT_USING_CACHE)
    if (((rt_ubase_t)s_gfx_info.framebuffer < 0x100000000ULL) && (total_slots > 0U))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH,
                             s_gfx_info.framebuffer,
                             (int)(total_slots * slot_bytes));
    }
#endif

    if (s_lcd_dev != RT_NULL)
    {
        (void)rt_device_control(s_lcd_dev, RTGRAPHIC_CTRL_PAN_DISPLAY, s_gfx_info.framebuffer);
    }
}

static rt_err_t nm_rtt_setup_offscreen(S_NM_VIDEO_CTX *flush_video_ctx)
{
    rt_uint32_t width  = (flush_video_ctx->u32Width > 0U) ? flush_video_ctx->u32Width : NM_DEFAULT_OFFSCREEN_W;
    rt_uint32_t height = (flush_video_ctx->u32Height > 0U) ? flush_video_ctx->u32Height : NM_DEFAULT_OFFSCREEN_H;
    rt_uint32_t bytes  = width * height * 2U;

    s_offscreen_fb = rt_malloc_align(bytes, NM_OFFSCREEN_ALIGN);
    if (s_offscreen_fb == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    nm_rtt_fill_nv12_black_slot((rt_uint8_t *)s_offscreen_fb, width, height, bytes);

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, s_offscreen_fb, (int)bytes);
#endif

    flush_video_ctx->eVideoType   = eNM_CTX_VIDEO_NV12;
    flush_video_ctx->u32Width     = width;
    flush_video_ctx->u32Height    = height;
    flush_video_ctx->u32DataSize  = bytes;
    flush_video_ctx->u32DataLimit = bytes;
    flush_video_ctx->pu8DataBuf   = (uint8_t *)PA2VA(s_offscreen_fb);

    LOG_W("LCD device '%s' unavailable; decoding video to offscreen NV12 (%ux%u).",
          NM_LCD_DEV_NAME, width, height);
    return RT_EOK;
}

static rt_err_t nm_rtt_init_video(S_NM_VIDEO_CTX *flush_video_ctx)
{
    rt_int32_t pixfmt = RTGRAPHIC_PIXEL_FORMAT_NV12;
    rt_uint32_t slot_bytes;
    rt_uint32_t vram_limit;

    s_lcd_dev = rt_device_find(NM_LCD_DEV_NAME);
    if (s_lcd_dev == RT_NULL)
    {
        return nm_rtt_setup_offscreen(flush_video_ctx);
    }

    if (rt_device_control(s_lcd_dev, RTGRAPHIC_CTRL_SET_MODE, &pixfmt) != RT_EOK)
    {
        s_lcd_dev = RT_NULL;
        return nm_rtt_setup_offscreen(flush_video_ctx);
    }

    rt_memset(&s_gfx_info, 0, sizeof(s_gfx_info));
    if (rt_device_control(s_lcd_dev, RTGRAPHIC_CTRL_GET_INFO, &s_gfx_info) != RT_EOK)
    {
        s_lcd_dev = RT_NULL;
        return nm_rtt_setup_offscreen(flush_video_ctx);
    }

    if (rt_device_open(s_lcd_dev, 0) != RT_EOK)
    {
        s_lcd_dev = RT_NULL;
        return nm_rtt_setup_offscreen(flush_video_ctx);
    }

    nm_rtt_clear_display_vram_black();
    (void)rt_device_control(s_lcd_dev, RTGRAPHIC_CTRL_POWERON, RT_NULL);

    slot_bytes = (uint32_t)s_gfx_info.width * (uint32_t)s_gfx_info.height * 2U;
    vram_limit = NM_VIDEO_RING_SLOTS * slot_bytes;

    if (s_video_ring_fb != RT_NULL)
    {
        rt_free_align(s_video_ring_fb);
        s_video_ring_fb = RT_NULL;
    }

    s_video_ring_fb = rt_malloc_align(vram_limit, NM_DISP_FB_ALIGN);
    if (s_video_ring_fb != RT_NULL)
    {
        rt_uint32_t i;

        for (i = 0U; i < NM_VIDEO_RING_SLOTS; i++)
        {
            nm_rtt_fill_nv12_black_slot((rt_uint8_t *)s_video_ring_fb + (i * slot_bytes),
                                        (rt_uint32_t)s_gfx_info.width,
                                        (rt_uint32_t)s_gfx_info.height,
                                        slot_bytes);
        }

#if defined(RT_USING_CACHE)
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE,
                             s_video_ring_fb,
                             (int)vram_limit);
#endif

        flush_video_ctx->eVideoType   = eNM_CTX_VIDEO_NV12;
        flush_video_ctx->u32Width     = (uint32_t)s_gfx_info.width;
        flush_video_ctx->u32Height    = (uint32_t)s_gfx_info.height;
        flush_video_ctx->u32DataSize  = slot_bytes;
        flush_video_ctx->u32DataLimit = vram_limit;
        flush_video_ctx->pu8DataBuf   = (uint8_t *)PA2VA(s_video_ring_fb);
        (void)nm_rtt_disp_worker_start();
        return RT_EOK;
    }

    vram_limit = (uint32_t)s_gfx_info.smem_len;
    flush_video_ctx->eVideoType   = eNM_CTX_VIDEO_NV12;
    flush_video_ctx->u32Width     = (uint32_t)s_gfx_info.width;
    flush_video_ctx->u32Height    = (uint32_t)s_gfx_info.height;
    flush_video_ctx->u32DataSize  = slot_bytes;
    flush_video_ctx->u32DataLimit = vram_limit;
    flush_video_ctx->pu8DataBuf   = (uint8_t *)s_gfx_info.framebuffer;
    (void)nm_rtt_disp_worker_start();

    return RT_EOK;
}

static void nm_rtt_apply_volume(rt_device_t snd_dev, rt_int32_t volume)
{
#if defined(RT_USING_AUDIO)
    struct rt_audio_caps caps;

    if (snd_dev == RT_NULL)
    {
        return;
    }

    rt_memset(&caps, 0, sizeof(caps));
    caps.main_type   = AUDIO_TYPE_MIXER;
    caps.sub_type    = AUDIO_MIXER_VOLUME;
    caps.udata.value = (int)volume;
    (void)rt_device_control(snd_dev, AUDIO_CTL_CONFIGURE, &caps);
#else
    RT_UNUSED(snd_dev);
    RT_UNUSED(volume);
#endif
}

static rt_err_t nm_rtt_init_audio(rt_uint32_t sample_rate, rt_uint32_t channels)
{
#if defined(RT_USING_AUDIO)
    struct rt_audio_caps caps;
    int stream;
    rt_err_t ret;

    s_snd_dev = rt_device_find(NM_SOUND_DEV_NAME);
    if (s_snd_dev == RT_NULL)
    {
        LOG_W("Audio device '%s' unavailable; continuing with silent PCM sink.", NM_SOUND_DEV_NAME);
        return RT_EOK;
    }

    ret = rt_device_open(s_snd_dev, RT_DEVICE_OFLAG_WRONLY);
    if (ret != RT_EOK)
    {
        LOG_W("Failed to open '%s' (%d); continuing without hardware audio output.",
              NM_SOUND_DEV_NAME, (int)ret);
        s_snd_dev = RT_NULL;
        return RT_EOK;
    }

    rt_memset(&caps, 0, sizeof(caps));
    caps.main_type               = AUDIO_TYPE_OUTPUT;
    caps.sub_type                = AUDIO_DSP_PARAM;
    caps.udata.config.samplerate = sample_rate;
    caps.udata.config.channels   = (rt_uint16_t)channels;
    caps.udata.config.samplebits = 16U;

    ret = rt_device_control(s_snd_dev, AUDIO_CTL_CONFIGURE, &caps);
    if (ret != RT_EOK)
    {
        LOG_W("AUDIO_CTL_CONFIGURE failed on '%s' (%d).", NM_SOUND_DEV_NAME, (int)ret);
    }

    /* Apply target volume before AUDIO_CTL_START so codec unmutes directly at target level */
    nm_rtt_apply_volume(s_snd_dev, s_cur_volume);

    stream = AUDIO_STREAM_REPLAY;
    ret = rt_device_control(s_snd_dev, AUDIO_CTL_START, &stream);
    if (ret != RT_EOK)
    {
        LOG_W("AUDIO_CTL_START failed on '%s' (%d).", NM_SOUND_DEV_NAME, (int)ret);
    }

    return RT_EOK;
#else
    RT_UNUSED(sample_rate);
    RT_UNUSED(channels);
    return RT_EOK;
#endif
}

static void nm_rtt_render_final(void)
{
    nm_rtt_disp_worker_stop();

    if (s_snd_dev != RT_NULL)
    {
        (void)rt_device_close(s_snd_dev);
        s_snd_dev = RT_NULL;
    }

    if (s_lcd_dev != RT_NULL)
    {
        int sync_next = 1;

        nm_rtt_clear_display_vram_black();
        (void)rt_device_control(s_lcd_dev, RTGRAPHIC_CTRL_WAIT_VSYNC, &sync_next);
        (void)rt_device_close(s_lcd_dev);
        s_lcd_dev = RT_NULL;
    }

    if (s_video_ring_fb != RT_NULL)
    {
        rt_free_align(s_video_ring_fb);
        s_video_ring_fb = RT_NULL;
    }

    if (s_offscreen_fb != RT_NULL)
    {
        rt_free_align(s_offscreen_fb);
        s_offscreen_fb = RT_NULL;
    }

    rt_memset(&s_gfx_info, 0, sizeof(s_gfx_info));
}

static int nm_rtt_render_init(uint32_t audio_sample_rate,
                              uint32_t audio_channels,
                              S_NM_VIDEO_CTX *flush_video_ctx)
{
    s_lcd_flushes  = 0U;
    s_audio_writes = 0U;

    if (flush_video_ctx != RT_NULL)
    {
        if (nm_rtt_init_video(flush_video_ctx) != RT_EOK)
        {
            nm_rtt_render_final();
            return -1;
        }
    }

    if (audio_channels > 0U)
    {
        if (nm_rtt_init_audio((rt_uint32_t)audio_sample_rate, (rt_uint32_t)audio_channels) != RT_EOK)
        {
            nm_rtt_render_final();
            return -1;
        }
    }

    return 0;
}

static void nm_rtt_render_video_flush(S_NM_VIDEO_CTX *video_ctx)
{
    if ((video_ctx == RT_NULL) || (video_ctx->pu8DataBuf == RT_NULL))
    {
        return;
    }

    if ((s_disp_thread != RT_NULL) && (s_disp_sem != RT_NULL))
    {
        rt_base_t level     = rt_hw_interrupt_disable();
        rt_bool_t need_wake = (s_pending_fb == RT_NULL) ? RT_TRUE : RT_FALSE;
        s_pending_fb        = video_ctx->pu8DataBuf;
        rt_hw_interrupt_enable(level);

        if (need_wake)
        {
            (void)rt_sem_release(s_disp_sem);
        }
        return;
    }

    if (s_lcd_dev != RT_NULL)
    {
        (void)rt_device_control(s_lcd_dev, RTGRAPHIC_CTRL_PAN_DISPLAY, video_ctx->pu8DataBuf);
    }

    s_lcd_flushes++;
}

static void nm_rtt_render_audio_flush(S_NM_AUDIO_CTX *audio_ctx)
{
    if ((audio_ctx == RT_NULL) || (audio_ctx->pu8DataBuf == RT_NULL) || (audio_ctx->u32DataSize == 0U))
    {
        return;
    }

    if (s_snd_dev != RT_NULL)
    {
        (void)rt_device_write(s_snd_dev, 0, audio_ctx->pu8DataBuf, audio_ctx->u32DataSize);
    }

    s_audio_writes++;
}

static int nm_rtt_render_set_volume(int volume)
{
    if ((volume < 0) || (volume > 99))
    {
        return -1;
    }

    s_cur_volume = (rt_int32_t)volume;
    if (s_snd_dev != RT_NULL)
    {
        nm_rtt_apply_volume(s_snd_dev, s_cur_volume);
    }

    return 0;
}

static const struct nm_render_ops s_rtt_render_ops =
{
    .init        = nm_rtt_render_init,
    .final       = nm_rtt_render_final,
    .video_flush = nm_rtt_render_video_flush,
    .audio_flush = nm_rtt_render_audio_flush,
    .set_volume  = nm_rtt_render_set_volume,
};

const struct nm_render_ops *nm_render_rtt_get_ops(void)
{
    return &s_rtt_render_ops;
}

rt_uint32_t nm_render_rtt_get_lcd_flushes(void)
{
    return s_lcd_flushes;
}

rt_uint32_t nm_render_rtt_get_audio_writes(void)
{
    return s_audio_writes;
}

rt_err_t nm_render_rtt_register(void)
{
    return (nm_player_register_render(&s_rtt_render_ops) == 0) ? RT_EOK : -RT_ERROR;
}

#endif /* defined(NU_PKG_USING_NVTMEDIA) */
