/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"
#include <stdarg.h>

rt_uint32_t g_gfx_smpl_fb_paddr = 0U;
uintptr_t g_gfx_smpl_fb_vaddr = 0U;

int gfx_demo_printf(const char *fmt, ...)
{
    va_list args;
    char log_buf[512];
    rt_bool_t locked = RT_FALSE;
    int len;

    if (fmt == RT_NULL)
    {
        return 0;
    }

    if ((rt_thread_self() != RT_NULL) && (rt_interrupt_get_nest() == 0))
    {
        if (nu_gfx_lock_print(GFX_OSAL_WAIT_FOREVER) == RT_EOK)
        {
            locked = RT_TRUE;
        }
    }

    va_start(args, fmt);
    len = rt_vsnprintf(log_buf, sizeof(log_buf), fmt, args);
    va_end(args);

    if (len > 0)
    {
        rt_kprintf("%s", log_buf);
    }

    if (locked)
    {
        (void)nu_gfx_unlock_print();
    }

    return len;
}

rt_err_t gfx_demo_fb_acquire(struct gfx_demo_fb_ctx *ctx)
{
    int pixfmt = RTGRAPHIC_PIXEL_FORMAT_ARGB888;

    if (ctx == RT_NULL)
    {
        return -RT_EINVAL;
    }

    rt_memset(ctx, 0, sizeof(*ctx));

    ctx->lcd_dev = rt_device_find("lcd");
    if (ctx->lcd_dev != RT_NULL)
    {
        (void)rt_device_control(ctx->lcd_dev, RTGRAPHIC_CTRL_SET_MODE, &pixfmt);
        if (rt_device_control(ctx->lcd_dev, RTGRAPHIC_CTRL_GET_INFO, &ctx->lcd_info) == RT_EOK)
        {
            if ((ctx->lcd_dev->open_flag & RT_DEVICE_OFLAG_OPEN) == 0U)
            {
                (void)rt_device_open(ctx->lcd_dev, RT_DEVICE_FLAG_RDWR);
            }
            (void)rt_device_control(ctx->lcd_dev, RTGRAPHIC_CTRL_POWERON, RT_NULL);
        }
    }

    if ((ctx->lcd_dev != RT_NULL) && (ctx->lcd_info.framebuffer != RT_NULL) && (ctx->lcd_info.width == LCD_WIDTH) &&
        (ctx->lcd_info.height == LCD_HEIGHT) && (ctx->lcd_info.bits_per_pixel == 32))
    {
        ctx->direct_lcd = RT_TRUE;
        ctx->staging_raw = RT_NULL;
        ctx->fb_paddr = (rt_uint32_t)VA2PA(ctx->lcd_info.framebuffer);
        ctx->fb_vaddr = (uintptr_t)PA2VA(ctx->fb_paddr);
        (void)rt_device_control(ctx->lcd_dev, RTGRAPHIC_CTRL_PAN_DISPLAY, ctx->lcd_info.framebuffer);
        return RT_EOK;
    }

    ctx->direct_lcd = RT_FALSE;
    ctx->staging_raw = rt_malloc_align(LCD_FB_SIZE_BYTES, 128);
    if (ctx->staging_raw == RT_NULL)
    {
        return -RT_ENOMEM;
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, ctx->staging_raw, LCD_FB_SIZE_BYTES);
#endif

    ctx->fb_paddr = (rt_uint32_t)VA2PA(ctx->staging_raw);
    ctx->fb_vaddr = (uintptr_t)PA2VA(ctx->fb_paddr);

    return RT_EOK;
}

void gfx_demo_fb_present(struct gfx_demo_fb_ctx *ctx)
{
    void *handle = RT_NULL;
    gfx_surface_t src;
    gfx_surface_t dst;

    if ((ctx == RT_NULL) || (ctx->lcd_dev == RT_NULL) || (ctx->lcd_info.framebuffer == RT_NULL))
    {
        return;
    }

    if (ctx->direct_lcd)
    {
        (void)rt_device_control(ctx->lcd_dev, RTGRAPHIC_CTRL_PAN_DISPLAY, ctx->lcd_info.framebuffer);
        return;
    }

    if ((gfx_open(&handle) == 0) && (handle != RT_NULL))
    {
        rt_memset(&src, 0, sizeof(src));
        src.planes[0] = (int)ctx->fb_paddr;
        src.width = LCD_WIDTH;
        src.height = LCD_HEIGHT;
        src.stride = LCD_WIDTH * 4;
        src.format = GFX_ARGB8888;
        src.rot = GFX_ROTATION_0;
        src.rect.tl.x = 0;
        src.rect.tl.y = 0;
        src.rect.br.x = LCD_WIDTH;
        src.rect.br.y = LCD_HEIGHT;

        rt_memset(&dst, 0, sizeof(dst));
        dst.planes[0] = (int)VA2PA(ctx->lcd_info.framebuffer);
        dst.width = (int)ctx->lcd_info.width;
        dst.height = (int)ctx->lcd_info.height;
        dst.stride = (int)ctx->lcd_info.pitch;
        dst.format = (ctx->lcd_info.bits_per_pixel == 16) ? GFX_RGB565 : GFX_ARGB8888;
        dst.clrcolor = (int)COLOR_LCD_BACKGROUND;
        dst.rot = GFX_ROTATION_0;
        dst.rect.tl.x = 0;
        dst.rect.tl.y = 0;
        dst.rect.br.x = (int)ctx->lcd_info.width;
        dst.rect.br.y = (int)ctx->lcd_info.height;

        /* Reset GC520L ROP/Transparency HW state (e.g. after Op 19 glyph session) before stretch-blit */
        (void)gfx_fill(handle, &dst);
        (void)gfx_blt(handle, &src, &dst);
        (void)gfx_finish(handle);
        (void)gfx_close(handle);
    }

    (void)rt_device_control(ctx->lcd_dev, RTGRAPHIC_CTRL_PAN_DISPLAY, ctx->lcd_info.framebuffer);
}

void gfx_demo_fb_release(struct gfx_demo_fb_ctx *ctx)
{
    if ((ctx != RT_NULL) && (ctx->staging_raw != RT_NULL))
    {
        rt_free_align(ctx->staging_raw);
        ctx->staging_raw = RT_NULL;
    }
}

/* IEEE 802.3 Standard CRC32 Checksum for T4 Verification */
uint32_t calculate_crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0; i < length; i++)
    {
        uint8_t byte = data[i];
        crc ^= byte;
        for (int j = 0; j < 8; j++)
        {
            uint32_t mask = -(crc & 1);
            crc = (crc >> 1) ^ (0xEDB88320UL & mask);
        }
    }
    return ~crc;
}

/* Highly directional asymmetric pattern (4 color quadrants + White Up-Arrow +
 * Red Top-Left marker) */
uint32_t gfx_get_directional_pattern_pixel(int x, int y, int w, int h)
{
    uint32_t c;
    int mid_x = w / 2;
    int mid_y = h / 2;

    /* 1. Four distinct color quadrants */
    if (y < mid_y)
    {
        c = (x < mid_x) ? 0xFF06B6D4UL  /* Top-Left: Cyan */
                        : 0xFFD946EFUL; /* Top-Right: Magenta */
    }
    else
    {
        c = (x < mid_x) ? 0xFFF59E0BUL  /* Bottom-Left: Amber */
                        : 0xFF3B82F6UL; /* Bottom-Right: Royal Blue */
    }

    /* Grid line separating quadrants */
    if (x == mid_x - 1 || x == mid_x || y == mid_y - 1 || y == mid_y)
    {
        c = 0xFF0F172AUL;
    }

    /* 2. Bold Directional Upward Arrow (Pure White) */
    if (y >= 8 && y <= 28)
    {
        int half_w = (y - 8);
        if (x >= (mid_x - half_w) && x <= (mid_x + half_w))
        {
            c = 0xFFFFFFFFUL;
        }
    }
    if (y > 28 && y <= 52)
    {
        if (x >= (mid_x - 5) && x <= (mid_x + 5))
        {
            c = 0xFFFFFFFFUL;
        }
    }

    /* 3. Top-Left Corner Unique Marker (Red Dot 8x8) for absolute orientation */
    if (x >= 6 && x <= 14 && y >= 6 && y <= 14)
    {
        c = 0xFFEF4444UL;
    }

    return c;
}

/* =========================================================================
 * Core GFX Sample Primitive Helper Wrappers
 * ========================================================================= */

int gfx_sample_clear(int dst_paddr, int width, int height, int rect_l, int rect_t, int rect_r, int rect_b,
                     uint32_t fill_color, enum gfx_format format)
{
    void *handle = NULL;
    gfx_surface_t surf;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&surf, 0, sizeof(surf));
    surf.planes[0] = dst_paddr;
    surf.width = width;
    surf.height = height;
    surf.stride = (format == GFX_RGB565) ? (width * 2) : (width * 4);
    surf.format = format;
    surf.clrcolor = fill_color;
    surf.rect.tl.x = rect_l;
    surf.rect.tl.y = rect_t;
    surf.rect.br.x = rect_r;
    surf.rect.br.y = rect_b;

    ret = gfx_fill(handle, &surf);
    gfx_finish(handle);
    gfx_close(handle);

    return ret;
}

int gfx_sample_clear2(int dst_paddr, int width, int height, int rect_l, int rect_t, int rect_r, int rect_b,
                      uint32_t fill_color, uint8_t global_alpha, enum gfx_format format)
{
    void *handle = NULL;
    gfx_surface_t surf;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&surf, 0, sizeof(surf));
    surf.planes[0] = dst_paddr;
    surf.width = width;
    surf.height = height;
    surf.stride = (format == GFX_RGB565) ? (width * 2) : (width * 4);
    surf.format = format;
    surf.clrcolor = fill_color;
    surf.global_alpha = (int)global_alpha;
    surf.blendfunc = GFX_ONE;
    surf.rect.tl.x = rect_l;
    surf.rect.tl.y = rect_t;
    surf.rect.br.x = rect_r;
    surf.rect.br.y = rect_b;

    gfx_enable(handle, GFX_GLOBAL_ALPHA);
    gfx_enable(handle, GFX_BLEND);
    ret = gfx_fill(handle, &surf);
    gfx_finish(handle);
    gfx_disable(handle, GFX_GLOBAL_ALPHA);
    gfx_disable(handle, GFX_BLEND);
    gfx_close(handle);

    return ret;
}

int gfx_sample_direct_blit(int src_paddr, int dst_paddr, int src_w, int src_h, int dst_w, int dst_h, int dst_x,
                           int dst_y, enum gfx_format format)
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int bpp = (format == GFX_RGB565) ? 2 : 4;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&src, 0, sizeof(src));
    src.planes[0] = src_paddr;
    src.width = src_w;
    src.height = src_h;
    src.stride = src_w * bpp;
    src.format = format;
    src.rot = GFX_ROTATION_0;
    src.rect.tl.x = 0;
    src.rect.tl.y = 0;
    src.rect.br.x = src_w;
    src.rect.br.y = src_h;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = dst_w;
    dst.height = dst_h;
    dst.stride = dst_w * bpp;
    dst.format = format;
    dst.rot = GFX_ROTATION_0;
    dst.rect.tl.x = dst_x;
    dst.rect.tl.y = dst_y;
    dst.rect.br.x = dst_x + src_w;
    dst.rect.br.y = dst_y + src_h;

    struct gfx_surface staged_src;
    struct gfx_buf *staged_buf = NULL;
    struct gfx_surface *blt_src = &src;

    if ((src.stride & 0x0F) != 0)
    {
        staged_buf = gfx_surface_stage(&src, NULL, &staged_src);
        if (!staged_buf)
        {
            gfx_close(handle);
            return -1;
        }
        blt_src = &staged_src;
    }

    ret = gfx_blt(handle, blt_src, &dst);
    gfx_finish(handle);

    if (staged_buf)
    {
        gfx_surface_free_staging(staged_buf);
    }
    gfx_close(handle);
    return ret;
}

int gfx_sample_blit_format(int src_paddr, enum gfx_format src_fmt, int src_w, int src_h, int dst_paddr,
                           enum gfx_format dst_fmt, int dst_w, int dst_h, int dst_x, int dst_y)
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int src_bpp = gfx_format_bpp(src_fmt);
    int dst_bpp = gfx_format_bpp(dst_fmt);
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&src, 0, sizeof(src));
    src.planes[0] = src_paddr;
    src.width = src_w;
    src.height = src_h;
    src.stride = src_w * src_bpp;
    src.format = src_fmt;
    src.rot = GFX_ROTATION_0;
    src.rect.tl.x = 0;
    src.rect.tl.y = 0;
    src.rect.br.x = src_w;
    src.rect.br.y = src_h;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = dst_w;
    dst.height = dst_h;
    dst.stride = dst_w * dst_bpp;
    dst.format = dst_fmt;
    dst.rot = GFX_ROTATION_0;
    dst.rect.tl.x = dst_x;
    dst.rect.tl.y = dst_y;
    dst.rect.br.x = dst_x + src_w;
    dst.rect.br.y = dst_y + src_h;

    struct gfx_surface staged_src2;
    struct gfx_buf *staged_buf2 = NULL;
    struct gfx_surface *blt_src2 = &src;

    if ((src.stride & 0x0F) != 0)
    {
        staged_buf2 = gfx_surface_stage(&src, NULL, &staged_src2);
        if (!staged_buf2)
        {
            gfx_close(handle);
            return -1;
        }
        blt_src2 = &staged_src2;
    }

    ret = gfx_blt(handle, blt_src2, &dst);
    gfx_finish(handle);

    if (staged_buf2)
    {
        gfx_surface_free_staging(staged_buf2);
    }
    gfx_close(handle);

    return ret;
}

int gfx_sample_csc(int y_paddr, int u_paddr, int v_paddr, int dst_paddr, int yuv_w, int yuv_h, int dst_w, int dst_h,
                   int dst_x, int dst_y, enum gfx_format yuv_fmt, enum gfx_format rgb_fmt)
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    int is_packed_yuv = (yuv_fmt == GFX_YUYV || yuv_fmt == GFX_UYVY);
    int src_stride = is_packed_yuv ? (yuv_w * 2) : yuv_w;

    memset(&src, 0, sizeof(src));
    src.planes[0] = y_paddr;
    src.planes[1] = u_paddr;
    src.planes[2] = v_paddr;
    src.width = yuv_w;
    src.height = yuv_h;
    src.stride = src_stride;
    src.format = yuv_fmt;
    src.rot = GFX_ROTATION_0;
    src.rect.tl.x = 0;
    src.rect.tl.y = 0;
    src.rect.br.x = yuv_w;
    src.rect.br.y = yuv_h;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = dst_w;
    dst.height = dst_h;
    dst.stride = (rgb_fmt == GFX_RGB565) ? (dst_w * 2) : (dst_w * 4);
    dst.format = rgb_fmt;
    dst.rot = GFX_ROTATION_0;
    dst.rect.tl.x = dst_x;
    dst.rect.tl.y = dst_y;
    dst.rect.br.x = dst_x + yuv_w;
    dst.rect.br.y = dst_y + yuv_h;

    ret = gfx_blt(handle, &src, &dst);
    gfx_finish(handle);
    gfx_close(handle);

    return ret;
}

int gfx_sample_stretch_blit(int src_paddr, int dst_paddr, int src_w, int src_h, int dst_w, int dst_h, int dst_x,
                            int dst_y, int scale_w, int scale_h, enum gfx_format format)
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&src, 0, sizeof(src));
    src.planes[0] = src_paddr;
    src.width = src_w;
    src.height = src_h;
    src.stride = src_w * 4;
    src.format = format;
    src.rot = GFX_ROTATION_0;
    src.rect.tl.x = 0;
    src.rect.tl.y = 0;
    src.rect.br.x = src_w;
    src.rect.br.y = src_h;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = dst_w;
    dst.height = dst_h;
    dst.stride = dst_w * 4;
    dst.format = format;
    dst.rot = GFX_ROTATION_0;
    dst.rect.tl.x = dst_x;
    dst.rect.tl.y = dst_y;
    dst.rect.br.x = dst_x + scale_w;
    dst.rect.br.y = dst_y + scale_h;

    struct gfx_surface staged_src;
    struct gfx_buf *staged_buf = NULL;
    struct gfx_surface *blt_src = &src;

    /* If application surface has unaligned stride, stage it with explicit helper */
    if ((src.stride & 0x0F) != 0)
    {
        staged_buf = gfx_surface_stage(&src, NULL, &staged_src);
        if (!staged_buf)
        {
            gfx_close(handle);
            return -1;
        }
        blt_src = &staged_src;
    }

    ret = gfx_blt(handle, blt_src, &dst);
    gfx_finish(handle);

    if (staged_buf)
    {
        gfx_surface_free_staging(staged_buf);
    }
    gfx_close(handle);

    return ret;
}

int gfx_sample_crop_and_rotate(int src_paddr, int dst_paddr, int crop_x, int crop_y, int crop_w, int crop_h, int src_w,
                               int src_h, int dst_w, int dst_h, int dst_x, int dst_y, int out_w, int out_h,
                               enum gfx_rotation rot, enum gfx_format format)
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&src, 0, sizeof(src));
    src.planes[0] = src_paddr;
    src.width = src_w;
    src.height = src_h;
    src.stride = src_w * 4;
    src.format = format;
    src.rot = GFX_ROTATION_0;
    src.rect.tl.x = crop_x;
    src.rect.tl.y = crop_y;
    src.rect.br.x = crop_x + crop_w;
    src.rect.br.y = crop_y + crop_h;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = dst_w;
    dst.height = dst_h;
    dst.stride = dst_w * 4;
    dst.format = format;
    dst.rot = rot;
    dst.rect.tl.x = dst_x;
    dst.rect.tl.y = dst_y;
    dst.rect.br.x = dst_x + out_w;
    dst.rect.br.y = dst_y + out_h;

    struct gfx_surface staged_src;
    struct gfx_buf *staged_buf = NULL;
    struct gfx_surface *blt_src = &src;

    if ((src.stride & 0x0F) != 0)
    {
        staged_buf = gfx_surface_stage(&src, NULL, &staged_src);
        if (!staged_buf)
        {
            gfx_close(handle);
            return -1;
        }
        blt_src = &staged_src;
    }

    ret = gfx_blt(handle, blt_src, &dst);
    gfx_finish(handle);

    if (staged_buf)
    {
        gfx_surface_free_staging(staged_buf);
    }
    gfx_close(handle);

    return ret;
}

int gfx_sample_alpha_blend(int src_paddr, int dst_paddr, int src_w, int src_h, int dst_w, int dst_h, int dst_x,
                           int dst_y, enum gfx_blend_func src_blend, enum gfx_blend_func dst_blend)
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&src, 0, sizeof(src));
    src.planes[0] = src_paddr;
    src.width = src_w;
    src.height = src_h;
    src.stride = src_w * 4;
    src.format = GFX_ARGB8888;
    src.rot = GFX_ROTATION_0;
    src.blendfunc = src_blend;
    src.rect.tl.x = 0;
    src.rect.tl.y = 0;
    src.rect.br.x = src_w;
    src.rect.br.y = src_h;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = dst_w;
    dst.height = dst_h;
    dst.stride = dst_w * 4;
    dst.format = GFX_ARGB8888;
    dst.rot = GFX_ROTATION_0;
    dst.blendfunc = dst_blend;
    dst.rect.tl.x = dst_x;
    dst.rect.tl.y = dst_y;
    dst.rect.br.x = dst_x + src_w;
    dst.rect.br.y = dst_y + src_h;

    struct gfx_surface staged_src;
    struct gfx_buf *staged_buf = NULL;
    struct gfx_surface *blt_src = &src;

    if ((src.stride & 0x0F) != 0)
    {
        staged_buf = gfx_surface_stage(&src, NULL, &staged_src);
        if (!staged_buf)
        {
            gfx_close(handle);
            return -1;
        }
        blt_src = &staged_src;
    }

    gfx_enable(handle, GFX_BLEND);
    ret = gfx_blt(handle, blt_src, &dst);
    gfx_finish(handle);
    gfx_disable(handle, GFX_BLEND);

    if (staged_buf)
    {
        gfx_surface_free_staging(staged_buf);
    }
    gfx_close(handle);

    return ret;
}

int gfx_sample_global_alpha(int src_paddr, int dst_paddr, int src_w, int src_h, int dst_w, int dst_h, int dst_x,
                            int dst_y, uint8_t global_alpha)
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&src, 0, sizeof(src));
    src.planes[0] = src_paddr;
    src.width = src_w;
    src.height = src_h;
    src.stride = src_w * 4;
    src.format = GFX_ARGB8888;
    src.rot = GFX_ROTATION_0;
    src.global_alpha = (int)global_alpha;
    src.blendfunc = GFX_SRC_ALPHA;
    src.rect.tl.x = 0;
    src.rect.tl.y = 0;
    src.rect.br.x = src_w;
    src.rect.br.y = src_h;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = dst_w;
    dst.height = dst_h;
    dst.stride = dst_w * 4;
    dst.format = GFX_ARGB8888;
    dst.rot = GFX_ROTATION_0;
    dst.blendfunc = GFX_ONE_MINUS_SRC_ALPHA;
    dst.rect.tl.x = dst_x;
    dst.rect.tl.y = dst_y;
    dst.rect.br.x = dst_x + src_w;
    dst.rect.br.y = dst_y + src_h;

    struct gfx_surface staged_src;
    struct gfx_buf *staged_buf = NULL;
    struct gfx_surface *blt_src = &src;

    /* If application surface has unaligned stride, use explicit staging helper */
    if ((src.stride & 0x0F) != 0)
    {
        staged_buf = gfx_surface_stage(&src, NULL, &staged_src);
        if (!staged_buf)
        {
            gfx_close(handle);
            return -1;
        }
        blt_src = &staged_src;
    }

    gfx_enable(handle, GFX_GLOBAL_ALPHA);
    gfx_enable(handle, GFX_BLEND);
    ret = gfx_blt(handle, blt_src, &dst);
    gfx_finish(handle);
    gfx_disable(handle, GFX_GLOBAL_ALPHA);
    gfx_disable(handle, GFX_BLEND);

    if (staged_buf)
    {
        gfx_surface_free_staging(staged_buf);
    }
    gfx_close(handle);

    return ret;
}

int gfx_sample_dither(int src_paddr, int dst_paddr, int width, int height)
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&src, 0, sizeof(src));
    src.planes[0] = src_paddr;
    src.width = width;
    src.height = height;
    src.stride = width * 4;
    src.format = GFX_ARGB8888;
    src.rot = GFX_ROTATION_0;
    src.rect.tl.x = 0;
    src.rect.tl.y = 0;
    src.rect.br.x = width;
    src.rect.br.y = height;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = width;
    dst.height = height;
    dst.stride = width * 2;
    dst.format = GFX_RGB565;
    dst.rot = GFX_ROTATION_0;
    dst.rect.tl.x = 0;
    dst.rect.tl.y = 0;
    dst.rect.br.x = width;
    dst.rect.br.y = height;

    gfx_enable(handle, GFX_DITHER);
    ret = gfx_blt(handle, &src, &dst);
    gfx_finish(handle);
    gfx_disable(handle, GFX_DITHER);
    gfx_close(handle);

    return ret;
}

int gfx_sample_multi_layer_blit(int *src_paddrs, int dst_paddr, int num_layers, int width, int height, int dst_x,
                                int dst_y)
{
    void *handle = NULL;
    gfx_surface_pair_t *sp[8];
    int n, ret = 0;
    int layers = (num_layers > 8) ? 8 : num_layers;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    rt_memset(sp, 0, sizeof(sp));
    for (n = 0; n < layers; n++)
    {
        sp[n] = (gfx_surface_pair_t *)rt_malloc(sizeof(gfx_surface_pair_t));
        if (!sp[n])
        {
            for (int k = 0; k < n; k++)
            {
                if (sp[k])
                {
                    rt_free(sp[k]);
                }
            }
            gfx_close(handle);
            return -1;
        }
        memset(sp[n], 0, sizeof(gfx_surface_pair_t));

        sp[n]->s.planes[0] = src_paddrs[n];
        sp[n]->s.width = width;
        sp[n]->s.height = height;
        sp[n]->s.stride = width * 4;
        sp[n]->s.format = GFX_ARGB8888;
        sp[n]->s.rot = GFX_ROTATION_0;
        sp[n]->s.blendfunc = GFX_ONE;
        sp[n]->s.rect.tl.x = 0;
        sp[n]->s.rect.tl.y = 0;
        sp[n]->s.rect.br.x = width;
        sp[n]->s.rect.br.y = height;

        static const int layer_offsets_x[3] = {4, 24, 14};
        static const int layer_offsets_y[3] = {4, 4, 24};
        int off_x = (n < 3) ? layer_offsets_x[n] : (n * 8);
        int off_y = (n < 3) ? layer_offsets_y[n] : (n * 8);

        int is_lcd = ((uint32_t)dst_paddr == (uint32_t)LCD_FB_PADDR);
        sp[n]->d.planes[0] = dst_paddr;
        sp[n]->d.width = is_lcd ? LCD_WIDTH : SAMPLE_TILE_W;
        sp[n]->d.height = is_lcd ? LCD_HEIGHT : SAMPLE_TILE_H;
        sp[n]->d.stride = is_lcd ? (LCD_WIDTH * 4) : (SAMPLE_TILE_W * 4);
        sp[n]->d.format = GFX_ARGB8888;
        sp[n]->d.rot = GFX_ROTATION_0;
        sp[n]->d.blendfunc = GFX_ONE_MINUS_SRC_ALPHA;
        sp[n]->d.rect.tl.x = dst_x + off_x;
        sp[n]->d.rect.tl.y = dst_y + off_y;
        sp[n]->d.rect.br.x = dst_x + off_x + width;
        sp[n]->d.rect.br.y = dst_y + off_y + height;
    }

    gfx_enable(handle, GFX_BLEND);
    ret = gfx_multi_blt(handle, sp, layers);
    gfx_finish(handle);
    gfx_disable(handle, GFX_BLEND);

    for (n = 0; n < layers; n++)
    {
        if (sp[n])
        {
            rt_free(sp[n]);
        }
    }
    gfx_close(handle);

    return ret;
}

int gfx_sample_multi_layer_blit_ex(int *src_paddrs, int dst_paddr, int num_layers, int width, int height, int dst_x,
                                   int dst_y, const gfx_multi_blt_cfg_t *cfg, const enum gfx_rotation *src_rots,
                                   enum gfx_rotation dst_rot)
{
    void *handle = NULL;
    gfx_surface_pair_t *sp[8];
    int n, ret = 0;
    int layers = (num_layers > 8) ? 8 : num_layers;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    rt_memset(sp, 0, sizeof(sp));
    for (n = 0; n < layers; n++)
    {
        sp[n] = (gfx_surface_pair_t *)rt_malloc(sizeof(gfx_surface_pair_t));
        if (!sp[n])
        {
            for (int k = 0; k < n; k++)
            {
                if (sp[k])
                {
                    rt_free(sp[k]);
                }
            }
            gfx_close(handle);
            return -1;
        }
        memset(sp[n], 0, sizeof(gfx_surface_pair_t));

        sp[n]->s.planes[0] = src_paddrs[n];
        sp[n]->s.width = width;
        sp[n]->s.height = height;
        sp[n]->s.stride = width * 4;
        sp[n]->s.format = GFX_ARGB8888;
        sp[n]->s.rot = (src_rots) ? src_rots[n] : GFX_ROTATION_0;
        sp[n]->s.blendfunc = GFX_ONE;
        sp[n]->s.rect.tl.x = 0;
        sp[n]->s.rect.tl.y = 0;
        sp[n]->s.rect.br.x = width;
        sp[n]->s.rect.br.y = height;

        static const int layer_offsets_x[8] = {4, 24, 14, 8, 16, 20, 12, 18};
        static const int layer_offsets_y[8] = {4, 4, 24, 18, 12, 8, 16, 20};
        int base_off_x = (n < 8) ? layer_offsets_x[n] : (n * 4);
        int base_off_y = (n < 8) ? layer_offsets_y[n] : (n * 4);

        int is_lcd = ((uint32_t)dst_paddr == (uint32_t)LCD_FB_PADDR);
        int tile_w = is_lcd ? LCD_WIDTH : SAMPLE_TILE_W;
        int tile_h = is_lcd ? LCD_HEIGHT : SAMPLE_TILE_H;

        int off_x = base_off_x;
        int off_y = base_off_y;
        if (dst_rot == GFX_ROTATION_90)
        {
            off_x = tile_w - height - base_off_y;
            off_y = base_off_x;
        }
        else if (dst_rot == GFX_ROTATION_180)
        {
            off_x = tile_w - width - base_off_x;
            off_y = tile_h - height - base_off_y;
        }
        else if (dst_rot == GFX_ROTATION_270)
        {
            off_x = base_off_y;
            off_y = tile_h - width - base_off_x;
        }

        sp[n]->d.planes[0] = dst_paddr;
        sp[n]->d.width = tile_w;
        sp[n]->d.height = tile_h;
        sp[n]->d.stride = is_lcd ? (LCD_WIDTH * 4) : (SAMPLE_TILE_W * 4);
        sp[n]->d.format = GFX_ARGB8888;
        sp[n]->d.rot = dst_rot;
        sp[n]->d.blendfunc = GFX_ONE_MINUS_SRC_ALPHA;
        sp[n]->d.rect.tl.x = dst_x + off_x;
        sp[n]->d.rect.tl.y = dst_y + off_y;
        sp[n]->d.rect.br.x = dst_x + off_x + width;
        sp[n]->d.rect.br.y = dst_y + off_y + height;
    }

    gfx_enable(handle, GFX_BLEND);
    ret = gfx_multi_blt_ex(handle, sp, layers, cfg);
    gfx_finish(handle);
    gfx_disable(handle, GFX_BLEND);

    for (n = 0; n < layers; n++)
    {
        if (sp[n])
        {
            rt_free(sp[n]);
        }
    }
    gfx_close(handle);

    return ret;
}

int gfx_sample_fast_copy(struct gfx_buf *dst_buf, struct gfx_buf *src_buf, int size_bytes)
{
    void *handle = NULL;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    ret = gfx_memcpy(handle, dst_buf, src_buf, size_bytes);
    gfx_finish(handle);
    gfx_close(handle);

    return ret;
}

void gfx_run_sample_step0_banners(void)
{
    /* Clear entire 1024x600 LCD screen to dark slate navy */
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, 0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_LCD_BACKGROUND,
                     GFX_ARGB8888);
}
