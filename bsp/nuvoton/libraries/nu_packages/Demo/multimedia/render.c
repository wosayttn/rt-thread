/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(BSP_USING_VDE) && defined(BSP_USING_DISP)

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_disp.h"
#include "vde_lib.h"
#include "render.h"

#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>
#include <stdint.h>
#include <string.h>

#undef LOG_TAG
#define LOG_TAG                 "mm.render"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define DEF_LAYER_NAME          "lcd"
#define SOUND_DEVICE_NAME       "sound0"
#define RENDER_RING_SLOTS       (12U)
#define RENDER_FB_ALIGN         (128U)

#if !defined(RTGRAPHIC_PIXEL_FORMAT_NV12)
#define RTGRAPHIC_PIXEL_FORMAT_NV12 (RTGRAPHIC_PIXEL_FORMAT_RESERVED + 1)
#endif

static rt_device_t                   s_psDevLcd       = RT_NULL;
static rt_device_t                   s_psSndDev       = RT_NULL;
static void                         *s_pvVideoRingFb  = RT_NULL;
static struct rt_device_graphic_info s_GfxInfo;
static int                           s_i32OrigLcdFmt  = -1;
static int                           s_i32VdeHandle   = -1;
static rt_mutex_t                    s_psRenderLock   = RT_NULL;
static volatile rt_bool_t            s_bSessionBusy   = RT_FALSE;
static const char                   *s_szSessionOwner = RT_NULL;

static rt_bool_t render_addr_is_cacheable(const void *addr)
{
    if (addr == RT_NULL)
    {
        return RT_FALSE;
    }

#if defined(UNCACHEABLE) && (UNCACHEABLE != 0UL)
    return (((rt_ubase_t)addr & (rt_ubase_t)UNCACHEABLE) == 0U) ? RT_TRUE : RT_FALSE;
#else
    return RT_TRUE;
#endif
}

static rt_err_t render_ensure_lock(void)
{
    if (s_psRenderLock != RT_NULL)
    {
        return RT_EOK;
    }

    s_psRenderLock = rt_mutex_create("mm_rnd", RT_IPC_FLAG_PRIO);
    if (s_psRenderLock == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    return RT_EOK;
}

rt_bool_t render_try_acquire_session(const char *owner)
{
    rt_base_t level;
    rt_bool_t acquired = RT_FALSE;

    level = rt_hw_interrupt_disable();
    if (!s_bSessionBusy)
    {
        s_bSessionBusy   = RT_TRUE;
        s_szSessionOwner = (owner != RT_NULL) ? owner : "multimedia";
        acquired         = RT_TRUE;
    }
    rt_hw_interrupt_enable(level);

    return acquired;
}

void render_release_session(void)
{
    rt_base_t level = rt_hw_interrupt_disable();
    s_bSessionBusy   = RT_FALSE;
    s_szSessionOwner = RT_NULL;
    rt_hw_interrupt_enable(level);
}

const char *render_get_session_owner(void)
{
    return (s_szSessionOwner != RT_NULL) ? s_szSessionOwner : "none";
}

static void render_fill_nv12_black_slot(rt_uint8_t *slot_base,
                                        rt_uint32_t width,
                                        rt_uint32_t height,
                                        rt_uint32_t slot_bytes)
{
    rt_uint32_t y_bytes = width * height;

    if ((slot_base == RT_NULL) || (y_bytes == 0U) || (slot_bytes < y_bytes))
    {
        return;
    }

    /* NV12 black: Y = 0x00, interleaved UV = 0x80 */
    rt_memset(slot_base, 0x00, y_bytes);
    if (slot_bytes > y_bytes)
    {
        rt_memset(slot_base + y_bytes, 0x80, slot_bytes - y_bytes);
    }
}

static void render_clear_display_vram_black(void)
{
    rt_uint32_t slot_bytes;
    rt_uint32_t total_slots;
    rt_uint32_t i;

    if ((s_GfxInfo.framebuffer == RT_NULL) ||
        (s_GfxInfo.width == 0U) ||
        (s_GfxInfo.height == 0U) ||
        (s_GfxInfo.smem_len == 0U))
    {
        return;
    }

    slot_bytes  = (rt_uint32_t)s_GfxInfo.width * (rt_uint32_t)s_GfxInfo.height * 2U;
    total_slots = ((rt_uint32_t)s_GfxInfo.smem_len >= slot_bytes)
                  ? ((rt_uint32_t)s_GfxInfo.smem_len / slot_bytes)
                  : 0U;

    for (i = 0U; i < total_slots; i++)
    {
        render_fill_nv12_black_slot((rt_uint8_t *)s_GfxInfo.framebuffer + ((size_t)i * slot_bytes),
                                    (rt_uint32_t)s_GfxInfo.width,
                                    (rt_uint32_t)s_GfxInfo.height,
                                    slot_bytes);
    }

#if defined(RT_USING_CACHE)
    if (render_addr_is_cacheable(s_GfxInfo.framebuffer) && (total_slots > 0U))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH,
                             s_GfxInfo.framebuffer,
                             (int)(total_slots * slot_bytes));
    }
#endif

    if (s_psDevLcd != RT_NULL)
    {
        (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_PAN_DISPLAY, s_GfxInfo.framebuffer);
    }
}

static void pic_flush(VDE_FLUSH_CXT *psVDEFlushCtx)
{
    if (psVDEFlushCtx == RT_NULL)
    {
        return;
    }

    if ((s_psDevLcd != RT_NULL) &&
        (psVDEFlushCtx->u32FrameBufAddr != 0U) &&
        (psVDEFlushCtx->u32FrameBufSize != 0U))
    {
        void *fb_va = (void *)(uintptr_t)PA2VA((uintptr_t)psVDEFlushCtx->u32FrameBufAddr);
        (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_PAN_DISPLAY, fb_va);
    }
}

void h264_nalu_received(uint8_t *data, size_t len)
{
    uint8_t *bs_ptr;
    uint32_t bs_len;
    uint32_t remain = 0U;

    if ((data == RT_NULL) || (len == 0U) || (s_psRenderLock == RT_NULL))
    {
        return;
    }

    if (rt_mutex_take(s_psRenderLock, RT_WAITING_FOREVER) != RT_EOK)
    {
        return;
    }

    if (s_i32VdeHandle >= 0)
    {
#if defined(RT_USING_CACHE)
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, data, (int)len);
#endif

        bs_ptr = data;
        bs_len = (uint32_t)len;

        do
        {
            int dec_rc = VDE_Decode(s_i32VdeHandle, bs_ptr, bs_len, RT_NULL, &remain);
            if (dec_rc != VDE_OK)
            {
                LOG_D("VDE_Decode status=%d (len=%lu, remain=%u)",
                      dec_rc,
                      (unsigned long)len,
                      (unsigned int)remain);
                break;
            }

            if (remain >= bs_len)
            {
                break;
            }

            bs_ptr += (bs_len - remain);
            bs_len  = remain;
        }
        while (remain > 0U);
    }

    (void)rt_mutex_release(s_psRenderLock);
}

void audio_pcm16_play(int16_t *data, size_t len)
{
    if ((data == RT_NULL) || (len == 0U) || (s_psRenderLock == RT_NULL))
    {
        return;
    }

    if (rt_mutex_take(s_psRenderLock, RT_WAITING_FOREVER) != RT_EOK)
    {
        return;
    }

    if (s_psSndDev != RT_NULL)
    {
        (void)rt_device_write(s_psSndDev, 0, (const void *)data, (rt_size_t)len);
    }

    (void)rt_mutex_release(s_psRenderLock);
}

static rt_err_t sound_fini_unlocked(void)
{
    if (s_psSndDev != RT_NULL)
    {
#if defined(RT_USING_AUDIO)
        int stream = AUDIO_STREAM_REPLAY;
        (void)rt_device_control(s_psSndDev, AUDIO_CTL_STOP, &stream);
#endif
        (void)rt_device_close(s_psSndDev);
        s_psSndDev = RT_NULL;
    }

    return RT_EOK;
}

static rt_err_t display_fini_unlocked(void)
{
    if (s_i32VdeHandle >= 0)
    {
        (void)VDE_Close(s_i32VdeHandle);
        s_i32VdeHandle = -1;
    }

    if (s_psDevLcd != RT_NULL)
    {
        int sync_next = 1;

        render_clear_display_vram_black();
        (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_WAIT_VSYNC, &sync_next);

        if (s_i32OrigLcdFmt >= 0)
        {
            if (rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_SET_MODE, &s_i32OrigLcdFmt) == RT_EOK)
            {
                if ((s_i32OrigLcdFmt != RTGRAPHIC_PIXEL_FORMAT_NV12) &&
                    (rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_GET_INFO, &s_GfxInfo) == RT_EOK) &&
                    (s_GfxInfo.framebuffer != RT_NULL) &&
                    (s_GfxInfo.smem_len > 0U))
                {
                    rt_memset(s_GfxInfo.framebuffer, 0x00, s_GfxInfo.smem_len);
#if defined(RT_USING_CACHE)
                    if (render_addr_is_cacheable(s_GfxInfo.framebuffer))
                    {
                        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH,
                                             s_GfxInfo.framebuffer,
                                             (int)s_GfxInfo.smem_len);
                    }
#endif
                    (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_PAN_DISPLAY, s_GfxInfo.framebuffer);
                }
            }
            s_i32OrigLcdFmt = -1;
        }

        (void)rt_device_close(s_psDevLcd);
        s_psDevLcd = RT_NULL;
    }

    if (s_pvVideoRingFb != RT_NULL)
    {
        rt_free_align(s_pvVideoRingFb);
        s_pvVideoRingFb = RT_NULL;
    }

    rt_memset(&s_GfxInfo, 0, sizeof(s_GfxInfo));
    return RT_EOK;
}

static rt_err_t display_init_unlocked(void)
{
    struct pp_params pp;
    int orig_fmt = -1;
    int pixfmt   = RTGRAPHIC_PIXEL_FORMAT_NV12;
    uint32_t slot_bytes;
    uint32_t ring_bytes;
    uint32_t dst_pa;
    uint32_t dst_bufsize;
    rt_err_t ret = -RT_ERROR;
    int vde_rc;

    s_psDevLcd = rt_device_find(DEF_LAYER_NAME);
    if (s_psDevLcd == RT_NULL)
    {
        LOG_E("Cannot find display device '%s'", DEF_LAYER_NAME);
        return -RT_ENOSYS;
    }

    s_i32OrigLcdFmt = -1;
    if (rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_GET_MODE, &orig_fmt) == RT_EOK)
    {
        s_i32OrigLcdFmt = orig_fmt;
    }

    ret = rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_SET_MODE, &pixfmt);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to set NV12 mode on '%s' (%d)", DEF_LAYER_NAME, (int)ret);
        s_i32OrigLcdFmt = -1;
        s_psDevLcd      = RT_NULL;
        return ret;
    }

    rt_memset(&s_GfxInfo, 0, sizeof(s_GfxInfo));
    ret = rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_GET_INFO, &s_GfxInfo);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to query display info on '%s' (%d)", DEF_LAYER_NAME, (int)ret);
        if (s_i32OrigLcdFmt >= 0)
        {
            (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_SET_MODE, &s_i32OrigLcdFmt);
            s_i32OrigLcdFmt = -1;
        }
        s_psDevLcd = RT_NULL;
        return ret;
    }

    ret = rt_device_open(s_psDevLcd, 0);
    if (ret != RT_EOK)
    {
        LOG_E("Failed to open display device '%s' (%d)", DEF_LAYER_NAME, (int)ret);
        if (s_i32OrigLcdFmt >= 0)
        {
            (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_SET_MODE, &s_i32OrigLcdFmt);
            s_i32OrigLcdFmt = -1;
        }
        s_psDevLcd = RT_NULL;
        return ret;
    }

    render_clear_display_vram_black();
    (void)rt_device_control(s_psDevLcd, RTGRAPHIC_CTRL_POWERON, RT_NULL);

    slot_bytes = (uint32_t)s_GfxInfo.width * (uint32_t)s_GfxInfo.height * 2U;
    ring_bytes = RENDER_RING_SLOTS * slot_bytes;

    s_pvVideoRingFb = rt_malloc_align(ring_bytes, RENDER_FB_ALIGN);
    if (s_pvVideoRingFb != RT_NULL)
    {
        uint32_t i;

        for (i = 0U; i < RENDER_RING_SLOTS; i++)
        {
            render_fill_nv12_black_slot((rt_uint8_t *)s_pvVideoRingFb + ((size_t)i * slot_bytes),
                                        (rt_uint32_t)s_GfxInfo.width,
                                        (rt_uint32_t)s_GfxInfo.height,
                                        slot_bytes);
        }

#if defined(RT_USING_CACHE)
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE,
                             s_pvVideoRingFb,
                             (int)ring_bytes);
#endif
        dst_pa      = (uint32_t)VA2PA(s_pvVideoRingFb);
        dst_bufsize = ring_bytes;
    }
    else
    {
        uint32_t fb_slots = ((uint32_t)s_GfxInfo.smem_len >= slot_bytes)
                            ? ((uint32_t)s_GfxInfo.smem_len / slot_bytes)
                            : 1U;
        dst_pa      = (uint32_t)VA2PA(s_GfxInfo.framebuffer);
        dst_bufsize = slot_bytes * fb_slots;
        LOG_W("12-slot NV12 ring allocation unavailable; falling back to LCD VRAM (%u slots)",
              (unsigned int)fb_slots);
    }

    s_i32VdeHandle = VDE_Open(VDE_CODEC_H264, pic_flush);
    if (s_i32VdeHandle < 0)
    {
        LOG_E("VDE_Open(H264) failed (%d)", s_i32VdeHandle);
        (void)display_fini_unlocked();
        return -RT_ERROR;
    }

    rt_memset(&pp, 0, sizeof(pp));
    pp.frame_buf_w        = (int)s_GfxInfo.width;
    pp.frame_buf_h        = (int)s_GfxInfo.height;
    pp.img_out_x          = 0;
    pp.img_out_y          = 0;
    pp.img_out_w          = (int)s_GfxInfo.width;
    pp.img_out_h          = (int)s_GfxInfo.height;
    pp.img_out_fmt        = VDE_PP_F_NV12;
    pp.rotation           = VDE_PP_ROTATION_NONE;
    pp.pp_out_dst         = dst_pa;
    pp.pp_out_dst_bufsize = dst_bufsize;

    vde_rc = VDE_PostProcess(s_i32VdeHandle, &pp);
    if (vde_rc != VDE_OK)
    {
        LOG_E("VDE_PostProcess failed (%d)", vde_rc);
        (void)display_fini_unlocked();
        return -RT_ERROR;
    }

    LOG_I("LCD Width: %u", (unsigned int)s_GfxInfo.width);
    LOG_I("LCD Height: %u", (unsigned int)s_GfxInfo.height);
    LOG_I("LCD bpp: %u", (unsigned int)s_GfxInfo.bits_per_pixel);
    LOG_I("LCD pixel format: %u", (unsigned int)s_GfxInfo.pixel_format);
    LOG_I("LCD frame buffer@%p (PP dst_pa=0x%08x, size=%u)",
          s_GfxInfo.framebuffer,
          (unsigned int)dst_pa,
          (unsigned int)dst_bufsize);

    return RT_EOK;
}

static rt_err_t sound_init_unlocked(void)
{
#if defined(RT_USING_AUDIO)
    struct rt_audio_caps caps;
    int stream;
    rt_err_t ret;

    s_psSndDev = rt_device_find(SOUND_DEVICE_NAME);
    if (s_psSndDev == RT_NULL)
    {
        LOG_W("Audio device '%s' not found; continuing with video only", SOUND_DEVICE_NAME);
        return RT_EOK;
    }

    ret = rt_device_open(s_psSndDev, RT_DEVICE_OFLAG_WRONLY);
    if (ret != RT_EOK)
    {
        LOG_W("Failed to open '%s' (%d); continuing with video only", SOUND_DEVICE_NAME, (int)ret);
        s_psSndDev = RT_NULL;
        return RT_EOK;
    }

    rt_memset(&caps, 0, sizeof(caps));
    caps.main_type               = AUDIO_TYPE_OUTPUT;
    caps.sub_type                = AUDIO_DSP_PARAM;
    caps.udata.config.samplerate = 8000;
    caps.udata.config.channels   = 1;
    caps.udata.config.samplebits = 16;

    ret = rt_device_control(s_psSndDev, AUDIO_CTL_CONFIGURE, &caps);
    if (ret != RT_EOK)
    {
        LOG_W("AUDIO_CTL_CONFIGURE failed on '%s' (%d)", SOUND_DEVICE_NAME, (int)ret);
    }

    stream = AUDIO_STREAM_REPLAY;
    ret = rt_device_control(s_psSndDev, AUDIO_CTL_START, &stream);
    if (ret != RT_EOK)
    {
        LOG_W("AUDIO_CTL_START failed on '%s' (%d)", SOUND_DEVICE_NAME, (int)ret);
    }

    return RT_EOK;
#else
    return RT_EOK;
#endif
}

rt_err_t render_init(void)
{
    rt_err_t ret;

    ret = render_ensure_lock();
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = rt_mutex_take(s_psRenderLock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    (void)sound_fini_unlocked();
    (void)display_fini_unlocked();

    (void)sound_init_unlocked();
    ret = display_init_unlocked();
    if (ret != RT_EOK)
    {
        (void)sound_fini_unlocked();
    }

    (void)rt_mutex_release(s_psRenderLock);
    return ret;
}

rt_err_t render_fini(void)
{
    rt_err_t ret;

    if (s_psRenderLock == RT_NULL)
    {
        return RT_EOK;
    }

    ret = rt_mutex_take(s_psRenderLock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }

    (void)sound_fini_unlocked();
    (void)display_fini_unlocked();

    (void)rt_mutex_release(s_psRenderLock);
    return RT_EOK;
}

#endif /* defined(BSP_USING_VDE) && defined(BSP_USING_DISP) */
