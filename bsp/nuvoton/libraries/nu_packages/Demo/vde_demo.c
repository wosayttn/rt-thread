/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(BSP_USING_VDE) && defined(BSP_USING_DISP) && (defined(NU_PKG_USING_VDE_DEMO) || defined(NU_PKG_USING_DEMO))

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_disp.h"
#include "vde_lib.h"
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>
#include <stdlib.h>
#include <string.h>
#if defined(RT_USING_DFS)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#undef LOG_TAG
#define LOG_TAG                     "vde.demo"
#define DBG_TAG                     LOG_TAG
#define DBG_LVL                     DBG_INFO
#include <rtdbg.h>

#define VDE_DEFAULT_H264_NAME       "default.264"
#define VDE_DEFAULT_JPEG_NAME       "default.jpg"
#define VDE_PATH_MAX_LEN            128U

#define VDE_DEMO_THREAD_PRIO        12
#define VDE_DEMO_THREAD_STACK       16384
#define VDE_DEMO_THREAD_SLICE       10
#define VDE_DEMO_LAYER_NAME         "lcd"

#define VDE_MAX_MULTI_H264          4
#define VDE_MAX_SOAK_JPEG           2
#define VDE_JPEG_TEST_W             320U
#define VDE_JPEG_TEST_H             240U
#define VDE_JPEG_RAW_NV12_BYTES     ((VDE_JPEG_TEST_W * VDE_JPEG_TEST_H * 3U) / 2U)
#define VDE_JPEG_PP_RGB565_BYTES    (VDE_JPEG_TEST_W * VDE_JPEG_TEST_H * 2U)
#define VDE_DMA_BUF_ALIGN           64U

struct vde_play_cfg
{
    rt_int32_t loops;
    rt_bool_t  vsync;
    char       file_path[VDE_PATH_MAX_LEN];
};

struct vde_multi_cfg
{
    rt_int32_t instances;
    rt_int32_t loops;
    rt_bool_t  vsync;
};

struct vde_soak_cfg
{
    rt_uint32_t duration_sec;
    rt_int32_t  h264_instances;
};

struct vde_jpeg_cfg
{
    rt_int32_t loops;
    char       file_path[VDE_PATH_MAX_LEN];
};

struct vde_h264_worker_ctx
{
    rt_int32_t           idx;
    rt_int32_t           loops;
    rt_bool_t            soak_mode;
    const rt_uint8_t    *bs_buf;
    rt_uint32_t          bs_len;
    struct pp_params     pp;
    void                *offscreen_buf;
    rt_sem_t             done_sem;
    volatile rt_uint32_t frames;
    volatile rt_uint32_t open_cycles;
    volatile rt_uint32_t errors;
};

struct vde_jpeg_worker_ctx
{
    rt_int32_t           idx;
    const rt_uint8_t    *jpg_buf;
    rt_uint32_t          jpg_len;
    rt_sem_t             done_sem;
    rt_uint32_t          ref_nv12_hash;
    rt_uint32_t          ref_rgb565_hash;
    volatile rt_uint32_t frames;
    volatile rt_uint32_t open_cycles;
    volatile rt_uint32_t errors;
};

struct vde_jpeg_flush_state
{
    rt_uint32_t width;
    rt_uint32_t height;
    rt_uint32_t addr;
    rt_uint32_t size;
    rt_uint32_t count;
};

static rt_device_t s_dev_lcd = RT_NULL;
static struct rt_device_graphic_info s_gfx_info;
static int s_orig_lcd_fmt = -1;
static volatile rt_bool_t s_vde_busy = RT_FALSE;
static volatile rt_bool_t s_vde_stop_req = RT_FALSE;
static volatile rt_bool_t s_wait_vsync = RT_TRUE;
static volatile rt_uint32_t s_presented_frames = 0U;
static struct vde_jpeg_flush_state s_jpeg_flush_info;

static rt_bool_t vde_addr_is_cacheable(const void *addr)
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

static rt_bool_t vde_try_acquire_session(void)
{
    rt_base_t level;
    rt_bool_t acquired = RT_FALSE;

    level = rt_hw_interrupt_disable();
    if (!s_vde_busy)
    {
        s_vde_busy     = RT_TRUE;
        s_vde_stop_req = RT_FALSE;
        acquired       = RT_TRUE;
    }
    rt_hw_interrupt_enable(level);

    return acquired;
}

static void vde_release_session(void)
{
    rt_base_t level = rt_hw_interrupt_disable();
    s_vde_busy = RT_FALSE;
    rt_hw_interrupt_enable(level);
}

static rt_uint32_t vde_fnv1a_hash(const rt_uint8_t *buf, rt_size_t len)
{
    rt_uint32_t hash = 2166136261U;
    rt_size_t i;

    for (i = 0U; i < len; i++)
    {
        hash ^= (rt_uint32_t)buf[i];
        hash *= 16777619U;
    }

    return hash;
}

static rt_bool_t vde_buf_has_variation(const rt_uint8_t *buf, rt_size_t len)
{
    rt_uint8_t first;
    rt_size_t i;

    if (buf == RT_NULL || len == 0U)
    {
        return RT_FALSE;
    }

    first = buf[0];
    for (i = 1U; i < len; i++)
    {
        if (buf[i] != first)
        {
            return RT_TRUE;
        }
    }

    return RT_FALSE;
}

static rt_bool_t vde_arg_is_number(const char *s)
{
    if ((s == RT_NULL) || (*s == '\0'))
    {
        return RT_FALSE;
    }
    if ((*s == '+') || (*s == '-'))
    {
        s++;
    }
    if (*s == '\0')
    {
        return RT_FALSE;
    }
    while (*s != '\0')
    {
        if ((*s < '0') || (*s > '9'))
        {
            return RT_FALSE;
        }
        s++;
    }
    return RT_TRUE;
}

static rt_err_t vde_load_media_file(const char *default_name,
                                    const char *custom_path,
                                    rt_uint8_t **out_buf,
                                    rt_uint32_t *out_len)
{
#if defined(RT_USING_DFS)
    static const char *const s_search_dirs[] =
    {
        "/rawnand",
        "/sd1",
        "/sd0",
        "/spinand",
        "/udisk",
        "/spinor",
        "/nfi",
        "/nand",
        "/sf",
        ""
    };
    char candidate[VDE_PATH_MAX_LEN];
    struct stat st;
    int fd = -1;
    rt_size_t i;
    rt_uint32_t file_size;
    rt_uint32_t alloc_size;
    rt_uint32_t total_read = 0U;
    rt_uint8_t *buf;

    if ((default_name == RT_NULL) || (out_buf == RT_NULL) || (out_len == RT_NULL))
    {
        return -RT_EINVAL;
    }

    *out_buf = RT_NULL;
    *out_len = 0U;

    if ((custom_path != RT_NULL) && (custom_path[0] != '\0'))
    {
        rt_snprintf(candidate, sizeof(candidate), "%s", custom_path);
        fd = open(candidate, O_RDONLY);
    }
    else
    {
        for (i = 0U; i < (sizeof(s_search_dirs) / sizeof(s_search_dirs[0])); i++)
        {
            if (s_search_dirs[i][0] != '\0')
            {
                rt_snprintf(candidate, sizeof(candidate), "%s/%s", s_search_dirs[i], default_name);
            }
            else
            {
                rt_snprintf(candidate, sizeof(candidate), "%s", default_name);
            }

            fd = open(candidate, O_RDONLY);
            if (fd >= 0)
            {
                break;
            }
        }
    }

    if (fd < 0)
    {
        LOG_E("Media file '%s' not found under /nfi, /sd1, /sd0, /nand, /udisk, or /sf.",
              ((custom_path != RT_NULL) && (custom_path[0] != '\0')) ? custom_path : default_name);
        return -RT_ENOENT;
    }

    if ((fstat(fd, &st) != 0) || (st.st_size <= 0))
    {
        close(fd);
        LOG_E("Media file '%s' is empty or unreadable.", candidate);
        return -RT_EIO;
    }

    file_size  = (rt_uint32_t)st.st_size;
    alloc_size = RT_ALIGN(file_size, VDE_DMA_BUF_ALIGN);
    buf        = (rt_uint8_t *)rt_malloc_align(alloc_size, VDE_DMA_BUF_ALIGN);
    if (buf == RT_NULL)
    {
        close(fd);
        LOG_E("Out of memory loading '%s' (%u bytes).", candidate, (unsigned int)file_size);
        return -RT_ENOMEM;
    }

    while (total_read < file_size)
    {
        ssize_t n = read(fd, buf + total_read, file_size - total_read);
        if (n <= 0)
        {
            close(fd);
            rt_free_align(buf);
            LOG_E("Read error on '%s' (%u/%u bytes).",
                  candidate, (unsigned int)total_read, (unsigned int)file_size);
            return -RT_EIO;
        }
        total_read += (rt_uint32_t)n;
    }
    close(fd);

    if (alloc_size > file_size)
    {
        rt_memset(buf + file_size, 0, alloc_size - file_size);
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, buf, (int)alloc_size);
#endif

    LOG_I("Loaded '%s' (%u bytes)", candidate, (unsigned int)file_size);
    *out_buf = buf;
    *out_len = file_size;
    return RT_EOK;
#else
    RT_UNUSED(default_name);
    RT_UNUSED(custom_path);
    RT_UNUSED(out_buf);
    RT_UNUSED(out_len);
    LOG_E("DFS is required to load media files.");
    return -RT_ENOSYS;
#endif
}

static rt_err_t vde_lcd_open_nv12(void)
{
    rt_err_t ret;
    int orig_fmt = -1;
    int pixfmt   = RTGRAPHIC_PIXEL_FORMAT_NV12;

    s_dev_lcd = rt_device_find(VDE_DEMO_LAYER_NAME);
    if (s_dev_lcd == RT_NULL)
    {
        return -RT_ENOSYS;
    }

    s_orig_lcd_fmt = -1;
    if (rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_GET_MODE, &orig_fmt) == RT_EOK)
    {
        s_orig_lcd_fmt = orig_fmt;
    }

    ret = rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_SET_MODE, &pixfmt);
    if (ret != RT_EOK)
    {
        s_orig_lcd_fmt = -1;
        s_dev_lcd      = RT_NULL;
        return ret;
    }

    ret = rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_GET_INFO, &s_gfx_info);
    if (ret != RT_EOK)
    {
        if (s_orig_lcd_fmt >= 0)
        {
            (void)rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_SET_MODE, &s_orig_lcd_fmt);
            s_orig_lcd_fmt = -1;
        }
        s_dev_lcd = RT_NULL;
        return ret;
    }

    ret = rt_device_open(s_dev_lcd, 0);
    if (ret != RT_EOK)
    {
        if (s_orig_lcd_fmt >= 0)
        {
            (void)rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_SET_MODE, &s_orig_lcd_fmt);
            s_orig_lcd_fmt = -1;
        }
        s_dev_lcd = RT_NULL;
        return ret;
    }

    rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_POWERON, RT_NULL);
    return RT_EOK;
}

static void vde_lcd_clear_nv12_front(void)
{
    rt_uint8_t *fb_va;
    rt_uint32_t luma_bytes;
    rt_uint32_t slot_bytes;
    rt_uint32_t total_slots;
    rt_uint32_t fb_pa;
    rt_uint32_t i;

    if ((s_dev_lcd == RT_NULL) ||
        (s_gfx_info.framebuffer == RT_NULL) ||
        (s_gfx_info.width == 0U) ||
        (s_gfx_info.height == 0U) ||
        (s_gfx_info.smem_len == 0U))
    {
        return;
    }

    fb_pa       = (rt_uint32_t)VA2PA(s_gfx_info.framebuffer);
    fb_va       = (rt_uint8_t *)PA2VA(fb_pa);
    luma_bytes  = (rt_uint32_t)s_gfx_info.width * (rt_uint32_t)s_gfx_info.height;
    slot_bytes  = luma_bytes * 2U;
    total_slots = ((rt_uint32_t)s_gfx_info.smem_len >= slot_bytes)
                  ? ((rt_uint32_t)s_gfx_info.smem_len / slot_bytes)
                  : 1U;

    for (i = 0U; i < total_slots; i++)
    {
        rt_uint8_t *slot_ptr = fb_va + ((rt_size_t)i * slot_bytes);

        rt_memset(slot_ptr, 0x00, luma_bytes);
        rt_memset(slot_ptr + luma_bytes, 0x80, slot_bytes - luma_bytes);
    }

#if defined(RT_USING_CACHE)
    if (vde_addr_is_cacheable(fb_va))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, fb_va, (int)(total_slots * slot_bytes));
    }
#endif

    rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_PAN_DISPLAY, (void *)(rt_ubase_t)fb_pa);
}

static void vde_lcd_close(void)
{
    if (s_dev_lcd != RT_NULL)
    {
        int sync_next = 1;

        vde_lcd_clear_nv12_front();
        (void)rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_WAIT_VSYNC, &sync_next);

        if (s_orig_lcd_fmt >= 0)
        {
            if (rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_SET_MODE, &s_orig_lcd_fmt) == RT_EOK)
            {
                if ((s_orig_lcd_fmt != RTGRAPHIC_PIXEL_FORMAT_NV12) &&
                    (rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_GET_INFO, &s_gfx_info) == RT_EOK) &&
                    (s_gfx_info.framebuffer != RT_NULL) &&
                    (s_gfx_info.smem_len > 0U))
                {
                    rt_memset(s_gfx_info.framebuffer, 0x00, s_gfx_info.smem_len);
#if defined(RT_USING_CACHE)
                    if (vde_addr_is_cacheable(s_gfx_info.framebuffer))
                    {
                        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH,
                                             s_gfx_info.framebuffer,
                                             (int)s_gfx_info.smem_len);
                    }
#endif
                    (void)rt_device_control(s_dev_lcd,
                                            RTGRAPHIC_CTRL_PAN_DISPLAY,
                                            s_gfx_info.framebuffer);
                }
            }
            s_orig_lcd_fmt = -1;
        }

        rt_device_close(s_dev_lcd);
        s_dev_lcd = RT_NULL;
    }
}

static void vde_pic_flush(VDE_FLUSH_CXT *flush_ctx)
{
    RT_ASSERT(flush_ctx != RT_NULL);

    if ((s_dev_lcd != RT_NULL) &&
        (flush_ctx->u32FrameBufAddr != 0U) &&
        (flush_ctx->u32FrameBufSize != 0U))
    {
        rt_device_control(s_dev_lcd,
                          RTGRAPHIC_CTRL_PAN_DISPLAY,
                          (void *)(rt_ubase_t)flush_ctx->u32FrameBufAddr);
        if (s_wait_vsync)
        {
            rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_WAIT_VSYNC, (void *)1);
        }
    }
    s_presented_frames++;
}

static void vde_jpeg_flush_cb(VDE_FLUSH_CXT *flush_ctx)
{
    if (flush_ctx != RT_NULL)
    {
        s_jpeg_flush_info.width  = (rt_uint32_t)flush_ctx->u32ImgWidth;
        s_jpeg_flush_info.height = (rt_uint32_t)flush_ctx->u32ImgHeight;
        s_jpeg_flush_info.addr   = (rt_uint32_t)flush_ctx->u32FrameBufAddr;
        s_jpeg_flush_info.size   = (rt_uint32_t)flush_ctx->u32FrameBufSize;
        s_jpeg_flush_info.count++;
    }
}

/*---------------------------------------------------------------------------*/
/* 1. Single-Instance H.264 Playback (`vde_demo` / `h264_demo`)              */
/*---------------------------------------------------------------------------*/
static void vde_h264_player_entry(void *parameter)
{
    struct vde_play_cfg cfg;
    struct pp_params pp;
    rt_uint8_t *file_buf = RT_NULL;
    rt_uint32_t file_len = 0U;
    rt_uint32_t fb_size;
    rt_uint32_t fb_pieces;
    rt_uint32_t fb_dma_addr;
    uint32_t pool_used = 0U;
    uint32_t pool_total = 0U;
    rt_int32_t loop_idx;

    rt_memset(&cfg, 0, sizeof(cfg));
    cfg.loops = 1;
    cfg.vsync = RT_TRUE;

    if (parameter != RT_NULL)
    {
        cfg = *((struct vde_play_cfg *)parameter);
        rt_free(parameter);
    }

    if (vde_load_media_file(VDE_DEFAULT_H264_NAME, cfg.file_path, &file_buf, &file_len) != RT_EOK)
    {
        vde_lcd_close();
        vde_release_session();
        return;
    }

    s_wait_vsync = cfg.vsync;
    fb_size      = (rt_uint32_t)(s_gfx_info.width * s_gfx_info.height * s_gfx_info.bits_per_pixel / 8U);
    fb_pieces    = s_gfx_info.smem_len / fb_size;
    fb_dma_addr  = (rt_uint32_t)VA2PA(s_gfx_info.framebuffer);

    rt_memset(&pp, 0, sizeof(pp));
    pp.frame_buf_w        = s_gfx_info.width;
    pp.frame_buf_h        = s_gfx_info.height;
    pp.img_out_x          = 0;
    pp.img_out_y          = 0;
    pp.img_out_w          = s_gfx_info.width;
    pp.img_out_h          = s_gfx_info.height;
    pp.img_out_fmt        = VDE_PP_F_NV12;
    pp.rotation           = VDE_PP_ROTATION_NONE;
    pp.pp_out_dst         = fb_dma_addr;
    pp.pp_out_dst_bufsize = fb_size * fb_pieces;

    LOG_I("H.264 playback start: loops=%d, vsync=%d, dst_pa=0x%08x (%u buffers)",
          (int)cfg.loops, (int)cfg.vsync, pp.pp_out_dst, (unsigned int)fb_pieces);

    for (loop_idx = 0; loop_idx < cfg.loops && !s_vde_stop_req; loop_idx++)
    {
        int handle;
        int ret;
        rt_uint8_t *bs_ptr;
        rt_uint32_t bs_len;
        rt_uint32_t total_len;
        uint32_t remain = 0U;
        rt_uint32_t call_cnt = 0U;
        rt_tick_t start_tick;
        rt_tick_t elapsed_ms;

        s_presented_frames = 0U;

        handle = VDE_Open(VDE_CODEC_H264, vde_pic_flush);
        if (handle < 0)
        {
            LOG_E("VDE_Open(H264) failed: %d", handle);
            break;
        }

        ret = VDE_PostProcess(handle, &pp);
        if (ret < 0)
        {
            LOG_E("VDE_PostProcess failed: %d", ret);
            VDE_Close(handle);
            break;
        }

        bs_ptr    = file_buf;
        bs_len    = file_len;
        total_len = bs_len;

        start_tick = rt_tick_get();

        do
        {
            ret = VDE_Decode(handle, bs_ptr, bs_len, RT_NULL, &remain);
            if (ret != VDE_OK)
            {
                LOG_E("VDE_Decode error: %d (call=%u, remain=%u/%u)",
                      ret, (unsigned int)call_cnt, (unsigned int)remain, (unsigned int)total_len);
                break;
            }

            if (remain >= bs_len)
            {
                break;
            }

            bs_ptr += (bs_len - remain);
            bs_len  = remain;
            call_cnt++;

            if ((call_cnt == 1U) || ((call_cnt % 30U) == 0U) || (remain == 0U))
            {
                LOG_I("[Loop %d/%d] Decoded %u frames (%u / %u bytes consumed)",
                      (int)(loop_idx + 1), (int)cfg.loops,
                      (unsigned int)s_presented_frames,
                      (unsigned int)(total_len - remain), (unsigned int)total_len);
            }
        }
        while (remain > 0U && !s_vde_stop_req);

        elapsed_ms = (rt_tick_get() - start_tick) * 1000U / RT_TICK_PER_SECOND;
        if (elapsed_ms == 0U)
        {
            elapsed_ms = 1U;
        }

        LOG_I("[Loop %d/%d] H.264 done: presented=%u frames, calls=%u, elapsed=%lu ms (~%lu fps)",
              (int)(loop_idx + 1),
              (int)cfg.loops,
              (unsigned int)s_presented_frames,
              (unsigned int)call_cnt,
              (unsigned long)elapsed_ms,
              (unsigned long)((s_presented_frames * 1000UL) / elapsed_ms));

        VDE_Close(handle);
    }

    rt_free_align(file_buf);

    (void)vde_get_pool_stats(&pool_used, &pool_total);
    LOG_I("H.264 pool check: used=%u / %u bytes (%s)",
          (unsigned int)pool_used, (unsigned int)pool_total,
          (pool_used == 0U) ? "NO LEAK" : "LEAK DETECTED");

    rt_thread_mdelay(500);
    vde_lcd_close();
    vde_release_session();
}

static int vde_demo(int argc, char **argv)
{
    rt_err_t ret;
    struct vde_play_cfg *cfg;
    rt_thread_t tid;
    int arg_idx = 1;

    if (!vde_try_acquire_session())
    {
        LOG_W("VDE demo/soak session is already running (use 'nu_vde_stop' to stop).");
        return -RT_EBUSY;
    }

    ret = vde_lcd_open_nv12();
    if (ret != RT_EOK)
    {
        LOG_E("Failed to initialize '%s' in NV12 mode (%d).", VDE_DEMO_LAYER_NAME, (int)ret);
        vde_release_session();
        return ret;
    }

    LOG_I("LCD: %ux%u, bpp=%u, fmt=%u, fb=%p, smem_len=%u",
          s_gfx_info.width,
          s_gfx_info.height,
          s_gfx_info.bits_per_pixel,
          s_gfx_info.pixel_format,
          s_gfx_info.framebuffer,
          s_gfx_info.smem_len);

    cfg = (struct vde_play_cfg *)rt_calloc(1, sizeof(struct vde_play_cfg));
    if (cfg == RT_NULL)
    {
        vde_lcd_close();
        vde_release_session();
        return -RT_ENOMEM;
    }

    if ((argc > arg_idx) && !vde_arg_is_number(argv[arg_idx]))
    {
        rt_snprintf(cfg->file_path, sizeof(cfg->file_path), "%s", argv[arg_idx]);
        arg_idx++;
    }

    cfg->loops = (argc > arg_idx) ? (rt_int32_t)atoi(argv[arg_idx]) : 1;
    if (cfg->loops <= 0)
    {
        cfg->loops = 1;
    }
    arg_idx++;
    cfg->vsync = ((argc > arg_idx) && (atoi(argv[arg_idx]) == 0)) ? RT_FALSE : RT_TRUE;

    tid = rt_thread_create("vdedemo",
                           vde_h264_player_entry,
                           cfg,
                           VDE_DEMO_THREAD_STACK,
                           VDE_DEMO_THREAD_PRIO,
                           VDE_DEMO_THREAD_SLICE);
    if (tid == RT_NULL)
    {
        rt_free(cfg);
        vde_lcd_close();
        vde_release_session();
        return -RT_ENOMEM;
    }

    rt_thread_startup(tid);
    return RT_EOK;
}
MSH_CMD_EXPORT_ALIAS(vde_demo, nu_vde_demo, H.264 VDE hardware playback demo: nu_vde_demo [loops] [vsync:1|0]);
MSH_CMD_EXPORT_ALIAS(vde_demo, nu_h264_demo, H.264 VDE hardware playback demo: nu_h264_demo [loops] [vsync:1|0]);

/*---------------------------------------------------------------------------*/
/* 2. Multi-Instance H.264 Worker & `vde_multi_demo`                         */
/*---------------------------------------------------------------------------*/
static void vde_h264_worker_entry(void *parameter)
{
    struct vde_h264_worker_ctx *wctx = (struct vde_h264_worker_ctx *)parameter;
    rt_int32_t loop_idx = 0;

    while (!s_vde_stop_req && (wctx->soak_mode || loop_idx < wctx->loops))
    {
        int handle;
        int ret;
        rt_uint8_t *bs_ptr;
        rt_uint32_t bs_len;
        uint32_t remain = 0U;

        handle = VDE_Open(VDE_CODEC_H264, RT_NULL);
        if (handle < 0)
        {
            LOG_E("[H264#%d] VDE_Open failed: %d", (int)wctx->idx, handle);
            wctx->errors++;
            rt_thread_mdelay(20);
            if (!wctx->soak_mode)
            {
                break;
            }
            continue;
        }

        ret = VDE_PostProcess(handle, &wctx->pp);
        if (ret != VDE_OK)
        {
            LOG_E("[H264#%d] VDE_PostProcess failed: %d", (int)wctx->idx, ret);
            wctx->errors++;
            VDE_Close(handle);
            break;
        }

        bs_ptr = (rt_uint8_t *)wctx->bs_buf;
        bs_len = wctx->bs_len;

        do
        {
            ret = VDE_Decode(handle, bs_ptr, bs_len, RT_NULL, &remain);
            if (ret != VDE_OK)
            {
                LOG_E("[H264#%d] VDE_Decode error: %d (remain=%u)",
                      (int)wctx->idx, ret, (unsigned int)remain);
                wctx->errors++;
                break;
            }

            if (remain >= bs_len)
            {
                break;
            }

            bs_ptr += (bs_len - remain);
            bs_len  = remain;
            wctx->frames++;

            if (s_wait_vsync && !wctx->soak_mode && wctx->idx == 0 && s_dev_lcd != RT_NULL)
            {
                rt_device_control(s_dev_lcd, RTGRAPHIC_CTRL_WAIT_VSYNC, (void *)1);
            }
            else
            {
                rt_thread_yield();
            }
        }
        while (remain > 0U && !s_vde_stop_req);

        if (VDE_Close(handle) != VDE_OK)
        {
            wctx->errors++;
        }
        wctx->open_cycles++;
        loop_idx++;
    }

    if (wctx->done_sem != RT_NULL)
    {
        rt_sem_release(wctx->done_sem);
    }
}

static rt_err_t vde_setup_h264_quadrant(struct vde_h264_worker_ctx *wctx,
                                        rt_int32_t idx,
                                        rt_int32_t total_inst,
                                        rt_bool_t has_lcd)
{
    rt_memset(&wctx->pp, 0, sizeof(wctx->pp));

    if (has_lcd)
    {
        rt_uint32_t fb_pa   = (rt_uint32_t)VA2PA(s_gfx_info.framebuffer);
        rt_uint32_t fb_size = (rt_uint32_t)(s_gfx_info.width * s_gfx_info.height * s_gfx_info.bits_per_pixel / 8U);
        rt_int32_t quad_w;
        rt_int32_t quad_h;

        if (total_inst == 1)
        {
            quad_w = (rt_int32_t)s_gfx_info.width & ~15;
            quad_h = (rt_int32_t)s_gfx_info.height & ~15;
            wctx->pp.img_out_x = 0;
            wctx->pp.img_out_y = 0;
        }
        else
        {
            quad_w = ((rt_int32_t)s_gfx_info.width / 2) & ~15;
            quad_h = ((rt_int32_t)s_gfx_info.height / 2) & ~15;
            wctx->pp.img_out_x = (idx & 1) ? ((int)s_gfx_info.width / 2) : 0;
            wctx->pp.img_out_y = (idx >= 2) ? ((int)s_gfx_info.height / 2) : 0;
        }

        wctx->pp.frame_buf_w        = (int)s_gfx_info.width;
        wctx->pp.frame_buf_h        = (int)s_gfx_info.height;
        wctx->pp.img_out_w          = (int)quad_w;
        wctx->pp.img_out_h          = (int)quad_h;
        wctx->pp.img_out_fmt        = VDE_PP_F_NV12;
        wctx->pp.rotation           = VDE_PP_ROTATION_NONE;
        wctx->pp.pp_out_dst         = fb_pa;
        wctx->pp.pp_out_dst_bufsize = fb_size;
    }
    else
    {
        rt_uint32_t out_w    = 480U;
        rt_uint32_t out_h    = 272U;
        rt_uint32_t buf_size = out_w * out_h * 2U;

        wctx->offscreen_buf = rt_malloc_align(buf_size, VDE_DMA_BUF_ALIGN);
        if (wctx->offscreen_buf == RT_NULL)
        {
            return -RT_ENOMEM;
        }
#if defined(RT_USING_CACHE)
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE,
                             wctx->offscreen_buf,
                             (int)buf_size);
#endif
        wctx->pp.frame_buf_w        = (int)out_w;
        wctx->pp.frame_buf_h        = (int)out_h;
        wctx->pp.img_out_x          = 0;
        wctx->pp.img_out_y          = 0;
        wctx->pp.img_out_w          = (int)out_w;
        wctx->pp.img_out_h          = (int)out_h;
        wctx->pp.img_out_fmt        = VDE_PP_F_NV12;
        wctx->pp.rotation           = VDE_PP_ROTATION_NONE;
        wctx->pp.pp_out_dst         = (rt_uint32_t)VA2PA(wctx->offscreen_buf);
        wctx->pp.pp_out_dst_bufsize = buf_size;
    }

    return RT_EOK;
}

static void vde_multi_coord_entry(void *parameter)
{
    struct vde_multi_cfg cfg = { VDE_MAX_MULTI_H264, 1, RT_FALSE };
    struct vde_h264_worker_ctx workers[VDE_MAX_MULTI_H264];
    rt_sem_t done_sem;
    rt_bool_t has_lcd;
    rt_uint8_t *bs_ptr;
    rt_uint32_t bs_len;
    rt_tick_t start_tick;
    rt_tick_t elapsed_ms;
    rt_uint32_t total_frames = 0U;
    rt_uint32_t total_errors = 0U;
    uint32_t pool_used = 0U;
    uint32_t pool_total = 0U;
    rt_int32_t started = 0;
    rt_int32_t i;

    if (parameter != RT_NULL)
    {
        cfg = *((struct vde_multi_cfg *)parameter);
        rt_free(parameter);
    }

    s_wait_vsync = cfg.vsync;

    if (vde_load_media_file(VDE_DEFAULT_H264_NAME, RT_NULL, &bs_ptr, &bs_len) != RT_EOK)
    {
        vde_release_session();
        return;
    }

    has_lcd = (vde_lcd_open_nv12() == RT_EOK) ? RT_TRUE : RT_FALSE;
    if (has_lcd)
    {
        vde_lcd_clear_nv12_front();
    }

    done_sem = rt_sem_create("vdem_sem", 0, RT_IPC_FLAG_FIFO);
    if (done_sem == RT_NULL)
    {
        LOG_E("Failed to create synchronization semaphore.");
        rt_free_align(bs_ptr);
        vde_lcd_close();
        vde_release_session();
        return;
    }

    rt_memset(workers, 0, sizeof(workers));
    start_tick = rt_tick_get();

    LOG_I("Multi-instance H.264 start: instances=%d, loops=%d, lcd=%s, vsync=%d",
          (int)cfg.instances, (int)cfg.loops,
          has_lcd ? "2x2-quadrant" : "offscreen", (int)cfg.vsync);

    for (i = 0; i < cfg.instances; i++)
    {
        char tname[RT_NAME_MAX];
        rt_thread_t tid;

        workers[i].idx       = i;
        workers[i].loops     = cfg.loops;
        workers[i].soak_mode = RT_FALSE;
        workers[i].bs_buf    = bs_ptr;
        workers[i].bs_len    = bs_len;
        workers[i].done_sem  = done_sem;

        if (vde_setup_h264_quadrant(&workers[i], i, cfg.instances, has_lcd) != RT_EOK)
        {
            LOG_E("Failed to allocate quadrant buffer for instance %d.", (int)i);
            total_errors++;
            break;
        }

        rt_snprintf(tname, sizeof(tname), "vdeh%d", (int)i);
        tid = rt_thread_create(tname,
                               vde_h264_worker_entry,
                               &workers[i],
                               VDE_DEMO_THREAD_STACK,
                               VDE_DEMO_THREAD_PRIO + 1,
                               VDE_DEMO_THREAD_SLICE);
        if (tid == RT_NULL)
        {
            LOG_E("Failed to spawn worker thread %s.", tname);
            total_errors++;
            break;
        }

        started++;
        rt_thread_startup(tid);
    }

    for (i = 0; i < started; i++)
    {
        rt_sem_take(done_sem, RT_WAITING_FOREVER);
    }

    elapsed_ms = (rt_tick_get() - start_tick) * 1000U / RT_TICK_PER_SECOND;
    if (elapsed_ms == 0U)
    {
        elapsed_ms = 1U;
    }

    for (i = 0; i < cfg.instances; i++)
    {
        total_frames += workers[i].frames;
        total_errors += workers[i].errors;
        if (workers[i].offscreen_buf != RT_NULL)
        {
            rt_free_align(workers[i].offscreen_buf);
            workers[i].offscreen_buf = RT_NULL;
        }
        if (i < started)
        {
            LOG_I("  [H264#%d] frames=%u, open_cycles=%u, errors=%u",
                  (int)i,
                  (unsigned int)workers[i].frames,
                  (unsigned int)workers[i].open_cycles,
                  (unsigned int)workers[i].errors);
        }
    }

    rt_sem_delete(done_sem);
    rt_free_align(bs_ptr);

    (void)vde_get_pool_stats(&pool_used, &pool_total);
    if (pool_used != 0U)
    {
        total_errors++;
    }

    LOG_I("[%s] Multi-H264 done: instances=%d, total_frames=%u, errors=%u, elapsed=%lu ms (~%lu aggregate fps), pool_used=%u/%u",
          (total_errors == 0U) ? "VDE MULTI PASS" : "VDE MULTI FAIL",
          (int)started,
          (unsigned int)total_frames,
          (unsigned int)total_errors,
          (unsigned long)elapsed_ms,
          (unsigned long)((total_frames * 1000UL) / elapsed_ms),
          (unsigned int)pool_used,
          (unsigned int)pool_total);

    rt_thread_mdelay(500);
    vde_lcd_close();
    vde_release_session();
}

static int vde_multi_demo(int argc, char **argv)
{
    struct vde_multi_cfg *cfg;
    rt_thread_t tid;

    if (!vde_try_acquire_session())
    {
        LOG_W("VDE demo/soak session is already running (use 'nu_vde_stop' to stop).");
        return -RT_EBUSY;
    }

    cfg = (struct vde_multi_cfg *)rt_malloc(sizeof(struct vde_multi_cfg));
    if (cfg == RT_NULL)
    {
        vde_release_session();
        return -RT_ENOMEM;
    }

    cfg->instances = (argc >= 2) ? (rt_int32_t)atoi(argv[1]) : VDE_MAX_MULTI_H264;
    if (cfg->instances < 1)
    {
        cfg->instances = 1;
    }
    else if (cfg->instances > VDE_MAX_MULTI_H264)
    {
        cfg->instances = VDE_MAX_MULTI_H264;
    }

    cfg->loops = (argc >= 3) ? (rt_int32_t)atoi(argv[2]) : 1;
    if (cfg->loops <= 0)
    {
        cfg->loops = 1;
    }
    cfg->vsync = ((argc >= 4) && (atoi(argv[3]) != 0)) ? RT_TRUE : RT_FALSE;

    tid = rt_thread_create("vdemulti",
                           vde_multi_coord_entry,
                           cfg,
                           VDE_DEMO_THREAD_STACK,
                           VDE_DEMO_THREAD_PRIO,
                           VDE_DEMO_THREAD_SLICE);
    if (tid == RT_NULL)
    {
        rt_free(cfg);
        vde_release_session();
        return -RT_ENOMEM;
    }

    rt_thread_startup(tid);
    return RT_EOK;
}
MSH_CMD_EXPORT_ALIAS(vde_multi_demo, nu_vde_multi_demo, Multi-instance H.264 2x2 playback: nu_vde_multi_demo [instances:1..4] [loops] [vsync:0|1]);

/*---------------------------------------------------------------------------*/
/* 3. JPEG Hardware Decode Verification (`vde_jpeg_demo` & Soak Worker)      */
/*---------------------------------------------------------------------------*/
static rt_err_t vde_jpeg_verify_once(const rt_uint8_t *jpg_ptr,
                                     rt_uint32_t jpg_len,
                                     rt_uint8_t *nv12_buf,
                                     rt_uint8_t *rgb565_buf,
                                     rt_uint32_t *ref_nv12_hash,
                                     rt_uint32_t *ref_rgb565_hash,
                                     pfnPicFlush flush_cb)
{
    struct pp_params pp;
    uint32_t remain = 0xFFFFFFFFU;
    rt_uint32_t cur_hash;
    int handle;
    int ret;

    /* Step A: Non-PP raw NV12 decode + bit-exact pixel checksum verification */
    rt_memset(nv12_buf, 0xA5, VDE_JPEG_RAW_NV12_BYTES);
#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, nv12_buf, (int)VDE_JPEG_RAW_NV12_BYTES);
#endif

    handle = VDE_Open(VDE_CODEC_JPEG, flush_cb);
    if (handle < 0)
    {
        LOG_E("VDE_Open(JPEG raw) failed: %d", handle);
        return -RT_ERROR;
    }

    ret = VDE_Decode(handle, (uint8_t *)jpg_ptr, jpg_len, nv12_buf, &remain);
    VDE_Close(handle);
    if (ret != VDE_OK || remain != 0U)
    {
        LOG_E("VDE_Decode(JPEG raw) failed: ret=%d, remain=%u", ret, (unsigned int)remain);
        return -RT_ERROR;
    }

    if (!vde_buf_has_variation(nv12_buf, VDE_JPEG_TEST_W * VDE_JPEG_TEST_H))
    {
        LOG_E("JPEG raw NV12 luma plane has no variation (poison/zero)!");
        return -RT_ERROR;
    }

    cur_hash = vde_fnv1a_hash(nv12_buf, VDE_JPEG_RAW_NV12_BYTES);
    if (*ref_nv12_hash == 0U)
    {
        *ref_nv12_hash = cur_hash;
    }
    else if (cur_hash != *ref_nv12_hash)
    {
        LOG_E("JPEG raw NV12 hash mismatch: got=0x%08x expected=0x%08x",
              (unsigned int)cur_hash, (unsigned int)*ref_nv12_hash);
        return -RT_ERROR;
    }

    /* Step B: PP-enabled RGB565 decode + bit-exact pixel checksum verification */
    rt_memset(rgb565_buf, 0x5A, VDE_JPEG_PP_RGB565_BYTES);
#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, rgb565_buf, (int)VDE_JPEG_PP_RGB565_BYTES);
#endif

    handle = VDE_Open(VDE_CODEC_JPEG, RT_NULL);
    if (handle < 0)
    {
        LOG_E("VDE_Open(JPEG PP) failed: %d", handle);
        return -RT_ERROR;
    }

    rt_memset(&pp, 0, sizeof(pp));
    pp.frame_buf_w        = (int)VDE_JPEG_TEST_W;
    pp.frame_buf_h        = (int)VDE_JPEG_TEST_H;
    pp.img_out_x          = 0;
    pp.img_out_y          = 0;
    pp.img_out_w          = (int)VDE_JPEG_TEST_W;
    pp.img_out_h          = (int)VDE_JPEG_TEST_H;
    pp.img_out_fmt        = VDE_PP_F_RGB565;
    pp.rotation           = VDE_PP_ROTATION_NONE;
    pp.pp_out_dst         = (rt_uint32_t)VA2PA(rgb565_buf);
    pp.pp_out_dst_bufsize = VDE_JPEG_PP_RGB565_BYTES;

    ret = VDE_PostProcess(handle, &pp);
    if (ret != VDE_OK)
    {
        LOG_E("VDE_PostProcess(JPEG PP) failed: %d", ret);
        VDE_Close(handle);
        return -RT_ERROR;
    }

    ret = VDE_Decode(handle, (uint8_t *)jpg_ptr, jpg_len, rgb565_buf, RT_NULL);
    VDE_Close(handle);
    if (ret != VDE_OK)
    {
        LOG_E("VDE_Decode(JPEG PP) failed: %d", ret);
        return -RT_ERROR;
    }

    if (!vde_buf_has_variation(rgb565_buf, VDE_JPEG_PP_RGB565_BYTES))
    {
        LOG_E("JPEG PP RGB565 output has no variation!");
        return -RT_ERROR;
    }

    cur_hash = vde_fnv1a_hash(rgb565_buf, VDE_JPEG_PP_RGB565_BYTES);
    if (*ref_rgb565_hash == 0U)
    {
        *ref_rgb565_hash = cur_hash;
    }
    else if (cur_hash != *ref_rgb565_hash)
    {
        LOG_E("JPEG PP RGB565 hash mismatch: got=0x%08x expected=0x%08x",
              (unsigned int)cur_hash, (unsigned int)*ref_rgb565_hash);
        return -RT_ERROR;
    }

    return RT_EOK;
}

static rt_err_t vde_jpeg_preview_lcd(rt_uint8_t *jpg_ptr, rt_uint32_t jpg_len)
{
    struct pp_params lcd_pp;
    rt_uint32_t fb_pa;
    rt_uint32_t fb_size;
    rt_err_t ret = RT_EOK;
    int handle;

    handle = VDE_Open(VDE_CODEC_JPEG, vde_pic_flush);
    if (handle < 0)
    {
        return -RT_ERROR;
    }

    fb_pa   = (rt_uint32_t)VA2PA(s_gfx_info.framebuffer);
    fb_size = (rt_uint32_t)(s_gfx_info.width * s_gfx_info.height * s_gfx_info.bits_per_pixel / 8U);

    rt_memset(&lcd_pp, 0, sizeof(lcd_pp));
    lcd_pp.frame_buf_w        = (int)s_gfx_info.width;
    lcd_pp.frame_buf_h        = (int)s_gfx_info.height;
    lcd_pp.img_out_w          = ((int)s_gfx_info.width >= (int)VDE_JPEG_TEST_W) ?
                                (int)VDE_JPEG_TEST_W : ((int)s_gfx_info.width & ~15);
    lcd_pp.img_out_h          = ((int)s_gfx_info.height >= (int)VDE_JPEG_TEST_H) ?
                                (int)VDE_JPEG_TEST_H : ((int)s_gfx_info.height & ~15);
    lcd_pp.img_out_x          = ((int)s_gfx_info.width - lcd_pp.img_out_w) / 2;
    lcd_pp.img_out_y          = ((int)s_gfx_info.height - lcd_pp.img_out_h) / 2;
    lcd_pp.img_out_fmt        = VDE_PP_F_NV12;
    lcd_pp.rotation           = VDE_PP_ROTATION_NONE;
    lcd_pp.pp_out_dst         = fb_pa;
    lcd_pp.pp_out_dst_bufsize = fb_size;

    s_wait_vsync = RT_FALSE;
    if (VDE_PostProcess(handle, &lcd_pp) != VDE_OK ||
        VDE_Decode(handle, jpg_ptr, jpg_len, RT_NULL, RT_NULL) != VDE_OK)
    {
        ret = -RT_ERROR;
    }

    VDE_Close(handle);
    return ret;
}

static void vde_jpeg_demo_entry(void *parameter)
{
    struct vde_jpeg_cfg cfg;
    rt_uint8_t *jpg_ptr = RT_NULL;
    rt_uint32_t jpg_len = 0U;
    rt_uint8_t *nv12_buf;
    rt_uint8_t *rgb565_buf;
    rt_uint32_t ref_nv12_hash = 0U;
    rt_uint32_t ref_rgb565_hash = 0U;
    rt_uint32_t errors = 0U;
    uint32_t pool_used = 0U;
    uint32_t pool_total = 0U;
    rt_bool_t has_lcd;
    rt_tick_t start_tick;
    rt_tick_t elapsed_ms;
    rt_int32_t i;

    rt_memset(&cfg, 0, sizeof(cfg));
    cfg.loops = 10;

    if (parameter != RT_NULL)
    {
        cfg = *((struct vde_jpeg_cfg *)parameter);
        rt_free(parameter);
    }

    if (vde_load_media_file(VDE_DEFAULT_JPEG_NAME, cfg.file_path, &jpg_ptr, &jpg_len) != RT_EOK)
    {
        vde_release_session();
        return;
    }

    nv12_buf   = (rt_uint8_t *)rt_malloc_align(VDE_JPEG_RAW_NV12_BYTES, VDE_DMA_BUF_ALIGN);
    rgb565_buf = (rt_uint8_t *)rt_malloc_align(VDE_JPEG_PP_RGB565_BYTES, VDE_DMA_BUF_ALIGN);
    if (nv12_buf == RT_NULL || rgb565_buf == RT_NULL)
    {
        LOG_E("Failed to allocate JPEG verification buffers.");
        if (nv12_buf != RT_NULL)
        {
            rt_free_align(nv12_buf);
        }
        if (rgb565_buf != RT_NULL)
        {
            rt_free_align(rgb565_buf);
        }
        rt_free_align(jpg_ptr);
        vde_release_session();
        return;
    }

    has_lcd = (vde_lcd_open_nv12() == RT_EOK) ? RT_TRUE : RT_FALSE;
    if (has_lcd)
    {
        vde_lcd_clear_nv12_front();
    }

    rt_memset(&s_jpeg_flush_info, 0, sizeof(s_jpeg_flush_info));
    start_tick = rt_tick_get();

    LOG_I("JPEG decode test start: loops=%d, stream=%u bytes (%ux%u baseline 4:2:0)",
          (int)cfg.loops, (unsigned int)jpg_len, VDE_JPEG_TEST_W, VDE_JPEG_TEST_H);

    for (i = 0; i < cfg.loops && !s_vde_stop_req; i++)
    {
        if (vde_jpeg_verify_once(jpg_ptr, jpg_len,
                                 nv12_buf, rgb565_buf,
                                 &ref_nv12_hash, &ref_rgb565_hash,
                                 vde_jpeg_flush_cb) != RT_EOK)
        {
            errors++;
            break;
        }

        if (s_jpeg_flush_info.width != VDE_JPEG_TEST_W ||
            s_jpeg_flush_info.height != VDE_JPEG_TEST_H ||
            s_jpeg_flush_info.size != VDE_JPEG_RAW_NV12_BYTES)
        {
            LOG_E("JPEG flush callback mismatch: %ux%u size=%u",
                  (unsigned int)s_jpeg_flush_info.width,
                  (unsigned int)s_jpeg_flush_info.height,
                  (unsigned int)s_jpeg_flush_info.size);
            errors++;
            break;
        }

        if (has_lcd && i == 0 && vde_jpeg_preview_lcd(jpg_ptr, jpg_len) != RT_EOK)
        {
            errors++;
            break;
        }
    }

    elapsed_ms = (rt_tick_get() - start_tick) * 1000U / RT_TICK_PER_SECOND;
    if (elapsed_ms == 0U)
    {
        elapsed_ms = 1U;
    }

    rt_free_align(nv12_buf);
    rt_free_align(rgb565_buf);
    rt_free_align(jpg_ptr);

    (void)vde_get_pool_stats(&pool_used, &pool_total);
    if (pool_used != 0U)
    {
        errors++;
    }

    LOG_I("[%s] JPEG decode done: loops=%d, nv12_crc=0x%08x, rgb565_crc=0x%08x, errors=%u, elapsed=%lu ms, pool_used=%u/%u",
          (errors == 0U) ? "VDE JPEG PASS" : "VDE JPEG FAIL",
          (int)i,
          (unsigned int)ref_nv12_hash,
          (unsigned int)ref_rgb565_hash,
          (unsigned int)errors,
          (unsigned long)elapsed_ms,
          (unsigned int)pool_used,
          (unsigned int)pool_total);

    if (has_lcd)
    {
        rt_thread_mdelay(500);
        vde_lcd_close();
    }
    vde_release_session();
}

static int vde_jpeg_demo(int argc, char **argv)
{
    struct vde_jpeg_cfg *cfg;
    rt_thread_t tid;
    int arg_idx = 1;

    if (!vde_try_acquire_session())
    {
        LOG_W("VDE demo/soak session is already running (use 'nu_vde_stop' to stop).");
        return -RT_EBUSY;
    }

    cfg = (struct vde_jpeg_cfg *)rt_calloc(1, sizeof(struct vde_jpeg_cfg));
    if (cfg == RT_NULL)
    {
        vde_release_session();
        return -RT_ENOMEM;
    }

    if ((argc > arg_idx) && !vde_arg_is_number(argv[arg_idx]))
    {
        rt_snprintf(cfg->file_path, sizeof(cfg->file_path), "%s", argv[arg_idx]);
        arg_idx++;
    }

    cfg->loops = (argc > arg_idx) ? (rt_int32_t)atoi(argv[arg_idx]) : 10;
    if (cfg->loops <= 0)
    {
        cfg->loops = 10;
    }

    tid = rt_thread_create("vdejpeg",
                           vde_jpeg_demo_entry,
                           cfg,
                           VDE_DEMO_THREAD_STACK,
                           VDE_DEMO_THREAD_PRIO,
                           VDE_DEMO_THREAD_SLICE);
    if (tid == RT_NULL)
    {
        rt_free(cfg);
        vde_release_session();
        return -RT_ENOMEM;
    }

    rt_thread_startup(tid);
    return RT_EOK;
}
MSH_CMD_EXPORT_ALIAS(vde_jpeg_demo, nu_vde_jpeg_demo, JPEG VDE hardware decode verification: nu_vde_jpeg_demo [loops]);

/*---------------------------------------------------------------------------*/
/* 4. Long-Duration Combined Multi-H.264 + Multi-JPEG Soak Test              */
/*---------------------------------------------------------------------------*/
static void vde_jpeg_soak_worker_entry(void *parameter)
{
    struct vde_jpeg_worker_ctx *jctx = (struct vde_jpeg_worker_ctx *)parameter;
    rt_uint8_t *nv12_buf;
    rt_uint8_t *rgb565_buf;

    nv12_buf   = (rt_uint8_t *)rt_malloc_align(VDE_JPEG_RAW_NV12_BYTES, VDE_DMA_BUF_ALIGN);
    rgb565_buf = (rt_uint8_t *)rt_malloc_align(VDE_JPEG_PP_RGB565_BYTES, VDE_DMA_BUF_ALIGN);
    if (nv12_buf == RT_NULL || rgb565_buf == RT_NULL)
    {
        jctx->errors++;
        if (nv12_buf != RT_NULL)
        {
            rt_free_align(nv12_buf);
        }
        if (rgb565_buf != RT_NULL)
        {
            rt_free_align(rgb565_buf);
        }
        rt_sem_release(jctx->done_sem);
        return;
    }

    while (!s_vde_stop_req)
    {
        if (vde_jpeg_verify_once(jctx->jpg_buf, jctx->jpg_len,
                                 nv12_buf, rgb565_buf,
                                 &jctx->ref_nv12_hash, &jctx->ref_rgb565_hash,
                                 RT_NULL) != RT_EOK)
        {
            jctx->errors++;
            break;
        }
        jctx->frames += 2U;
        jctx->open_cycles += 2U;
        rt_thread_mdelay(5);
    }

    rt_free_align(nv12_buf);
    rt_free_align(rgb565_buf);
    rt_sem_release(jctx->done_sem);
}

static rt_uint32_t vde_soak_log_progress(const struct vde_h264_worker_ctx *h264_workers,
                                         rt_int32_t h264_count,
                                         const struct vde_jpeg_worker_ctx *jpeg_workers,
                                         rt_uint32_t elapsed_s,
                                         rt_uint32_t duration_s)
{
    rt_uint32_t cur_h264 = 0U;
    rt_uint32_t cur_jpeg = 0U;
    rt_uint32_t cur_err  = 0U;
    uint32_t pool_used   = 0U;
    uint32_t pool_total  = 0U;
    rt_int32_t i;

    for (i = 0; i < h264_count; i++)
    {
        cur_h264 += h264_workers[i].frames;
        cur_err  += h264_workers[i].errors;
    }
    for (i = 0; i < VDE_MAX_SOAK_JPEG; i++)
    {
        cur_jpeg += jpeg_workers[i].frames;
        cur_err  += jpeg_workers[i].errors;
    }
    (void)vde_get_pool_stats(&pool_used, &pool_total);

    LOG_I("[Soak %u/%u s] h264_frames=%u, jpeg_decodes=%u, errors=%u, pool=%u/%u KB",
          (unsigned int)elapsed_s,
          (unsigned int)duration_s,
          (unsigned int)cur_h264,
          (unsigned int)cur_jpeg,
          (unsigned int)cur_err,
          (unsigned int)(pool_used / 1024U),
          (unsigned int)(pool_total / 1024U));

    return cur_err;
}

static void vde_soak_coord_entry(void *parameter)
{
    struct vde_soak_cfg cfg = { 30U, VDE_MAX_MULTI_H264 };
    struct vde_h264_worker_ctx h264_workers[VDE_MAX_MULTI_H264];
    struct vde_jpeg_worker_ctx jpeg_workers[VDE_MAX_SOAK_JPEG];
    rt_sem_t done_sem;
    rt_bool_t has_lcd;
    rt_uint8_t *h264_ptr;
    rt_uint32_t h264_len;
    rt_uint8_t *jpg_ptr;
    rt_uint32_t jpg_len;
    rt_tick_t start_tick;
    rt_tick_t duration_ticks;
    rt_tick_t next_report_tick;
    rt_uint32_t total_h264_frames = 0U;
    rt_uint32_t total_jpeg_frames = 0U;
    rt_uint32_t total_cycles = 0U;
    rt_uint32_t total_errors = 0U;
    uint32_t pool_used = 0U;
    uint32_t pool_total = 0U;
    rt_int32_t started_workers = 0;
    rt_int32_t i;

    if (parameter != RT_NULL)
    {
        cfg = *((struct vde_soak_cfg *)parameter);
        rt_free(parameter);
    }

    s_wait_vsync = RT_FALSE;

    if (vde_load_media_file(VDE_DEFAULT_H264_NAME, RT_NULL, &h264_ptr, &h264_len) != RT_EOK)
    {
        vde_release_session();
        return;
    }
    if (vde_load_media_file(VDE_DEFAULT_JPEG_NAME, RT_NULL, &jpg_ptr, &jpg_len) != RT_EOK)
    {
        rt_free_align(h264_ptr);
        vde_release_session();
        return;
    }

    has_lcd = (vde_lcd_open_nv12() == RT_EOK) ? RT_TRUE : RT_FALSE;
    if (has_lcd)
    {
        vde_lcd_clear_nv12_front();
    }

    done_sem = rt_sem_create("vdesoak", 0, RT_IPC_FLAG_FIFO);
    if (done_sem == RT_NULL)
    {
        LOG_E("Failed to create soak completion semaphore.");
        rt_free_align(jpg_ptr);
        rt_free_align(h264_ptr);
        vde_lcd_close();
        vde_release_session();
        return;
    }

    rt_memset(h264_workers, 0, sizeof(h264_workers));
    rt_memset(jpeg_workers, 0, sizeof(jpeg_workers));

    LOG_I("VDE soak test start: duration=%u sec, h264_workers=%d, jpeg_workers=%d, lcd=%s",
          (unsigned int)cfg.duration_sec,
          (int)cfg.h264_instances,
          VDE_MAX_SOAK_JPEG,
          has_lcd ? "on" : "offscreen");

    start_tick       = rt_tick_get();
    duration_ticks   = (rt_tick_t)cfg.duration_sec * RT_TICK_PER_SECOND;
    next_report_tick = start_tick + (5U * RT_TICK_PER_SECOND);

    for (i = 0; i < cfg.h264_instances; i++)
    {
        char tname[RT_NAME_MAX];
        rt_thread_t tid;

        h264_workers[i].idx       = i;
        h264_workers[i].loops     = 0;
        h264_workers[i].soak_mode = RT_TRUE;
        h264_workers[i].bs_buf    = h264_ptr;
        h264_workers[i].bs_len    = h264_len;
        h264_workers[i].done_sem  = done_sem;

        if (vde_setup_h264_quadrant(&h264_workers[i], i, cfg.h264_instances, has_lcd) != RT_EOK)
        {
            LOG_E("Failed to setup soak H264 worker %d.", (int)i);
            total_errors++;
            break;
        }

        rt_snprintf(tname, sizeof(tname), "vdesh%d", (int)i);
        tid = rt_thread_create(tname,
                               vde_h264_worker_entry,
                               &h264_workers[i],
                               VDE_DEMO_THREAD_STACK,
                               VDE_DEMO_THREAD_PRIO + 1,
                               VDE_DEMO_THREAD_SLICE);
        if (tid == RT_NULL)
        {
            total_errors++;
            break;
        }
        started_workers++;
        rt_thread_startup(tid);
    }

    for (i = 0; i < VDE_MAX_SOAK_JPEG && total_errors == 0U; i++)
    {
        char tname[RT_NAME_MAX];
        rt_thread_t tid;

        jpeg_workers[i].idx      = i;
        jpeg_workers[i].jpg_buf  = jpg_ptr;
        jpeg_workers[i].jpg_len  = jpg_len;
        jpeg_workers[i].done_sem = done_sem;

        rt_snprintf(tname, sizeof(tname), "vdesj%d", (int)i);
        tid = rt_thread_create(tname,
                               vde_jpeg_soak_worker_entry,
                               &jpeg_workers[i],
                               VDE_DEMO_THREAD_STACK,
                               VDE_DEMO_THREAD_PRIO + 1,
                               VDE_DEMO_THREAD_SLICE);
        if (tid == RT_NULL)
        {
            total_errors++;
            break;
        }
        started_workers++;
        rt_thread_startup(tid);
    }

    while ((total_errors == 0U) && !s_vde_stop_req && ((rt_tick_get() - start_tick) < duration_ticks))
    {
        rt_thread_mdelay(200);

        if ((rt_tick_t)(rt_tick_get() - next_report_tick) < (RT_TICK_MAX / 2U))
        {
            rt_uint32_t elapsed_s = (rt_uint32_t)((rt_tick_get() - start_tick) / RT_TICK_PER_SECOND);
            rt_uint32_t cur_err   = vde_soak_log_progress(h264_workers,
                                                          cfg.h264_instances,
                                                          jpeg_workers,
                                                          elapsed_s,
                                                          cfg.duration_sec);
            if (cur_err > 0U)
            {
                break;
            }
            next_report_tick += (5U * RT_TICK_PER_SECOND);
        }
    }

    s_vde_stop_req = RT_TRUE;
    for (i = 0; i < started_workers; i++)
    {
        rt_sem_take(done_sem, RT_WAITING_FOREVER);
    }

    for (i = 0; i < cfg.h264_instances; i++)
    {
        total_h264_frames += h264_workers[i].frames;
        total_cycles      += h264_workers[i].open_cycles;
        total_errors      += h264_workers[i].errors;
        if (h264_workers[i].offscreen_buf != RT_NULL)
        {
            rt_free_align(h264_workers[i].offscreen_buf);
            h264_workers[i].offscreen_buf = RT_NULL;
        }
    }
    for (i = 0; i < VDE_MAX_SOAK_JPEG; i++)
    {
        total_jpeg_frames += jpeg_workers[i].frames;
        total_cycles      += jpeg_workers[i].open_cycles;
        total_errors      += jpeg_workers[i].errors;
    }

    rt_sem_delete(done_sem);
    rt_free_align(jpg_ptr);
    rt_free_align(h264_ptr);

    (void)vde_get_pool_stats(&pool_used, &pool_total);
    if (pool_used != 0U)
    {
        LOG_E("VDE DMA pool leak detected after closing all instances: %u bytes remain allocated!",
              (unsigned int)pool_used);
        total_errors++;
    }

    LOG_I("[%s] h264_frames=%u, jpeg_decodes=%u, open_close_cycles=%u, errors=%u, final_pool_used=%u/%u bytes",
          (total_errors == 0U && total_h264_frames > 0U && total_jpeg_frames > 0U) ?
          "VDE SOAK PASS" : "VDE SOAK FAIL",
          (unsigned int)total_h264_frames,
          (unsigned int)total_jpeg_frames,
          (unsigned int)total_cycles,
          (unsigned int)total_errors,
          (unsigned int)pool_used,
          (unsigned int)pool_total);

    vde_lcd_close();
    vde_release_session();
}

static int vde_soak_test(int argc, char **argv)
{
    struct vde_soak_cfg *cfg;
    rt_int32_t duration;
    rt_thread_t tid;

    if (!vde_try_acquire_session())
    {
        LOG_W("VDE demo/soak session is already running (use 'nu_vde_stop' to stop).");
        return -RT_EBUSY;
    }

    cfg = (struct vde_soak_cfg *)rt_malloc(sizeof(struct vde_soak_cfg));
    if (cfg == RT_NULL)
    {
        vde_release_session();
        return -RT_ENOMEM;
    }

    duration          = (argc >= 2) ? (rt_int32_t)atoi(argv[1]) : 30;
    cfg->duration_sec = (duration > 0) ? (rt_uint32_t)duration : 30U;

    cfg->h264_instances = (argc >= 3) ? (rt_int32_t)atoi(argv[2]) : VDE_MAX_MULTI_H264;
    if (cfg->h264_instances < 1)
    {
        cfg->h264_instances = 1;
    }
    else if (cfg->h264_instances > VDE_MAX_MULTI_H264)
    {
        cfg->h264_instances = VDE_MAX_MULTI_H264;
    }

    tid = rt_thread_create("vdesoak",
                           vde_soak_coord_entry,
                           cfg,
                           VDE_DEMO_THREAD_STACK,
                           VDE_DEMO_THREAD_PRIO,
                           VDE_DEMO_THREAD_SLICE);
    if (tid == RT_NULL)
    {
        rt_free(cfg);
        vde_release_session();
        return -RT_ENOMEM;
    }

    rt_thread_startup(tid);
    return RT_EOK;
}
MSH_CMD_EXPORT_ALIAS(vde_soak_test, nu_vde_soak_test, Long-duration multi-H264 + JPEG soak test: nu_vde_soak_test [duration_sec] [h264_instances:1..4]);

static int vde_stop(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (!s_vde_busy)
    {
        LOG_I("No active VDE demo/soak session.");
        return RT_EOK;
    }

    s_vde_stop_req = RT_TRUE;
    LOG_I("Stop signal sent to active VDE session.");
    return RT_EOK;
}
MSH_CMD_EXPORT_ALIAS(vde_stop, nu_vde_stop, Stop active VDE demo or soak session);

#endif /* defined(BSP_USING_VDE) && defined(BSP_USING_DISP) */
