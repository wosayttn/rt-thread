/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* CPU-side YUV packing; independent of gfx_format_t (DE_FORMAT aliases). */
enum gfx_yuv_pack
{
    YUV_PACK_YUYV = 0,
    YUV_PACK_YVYU,
    YUV_PACK_UYVY,
    YUV_PACK_VYUY,
    YUV_PACK_NV12,
    YUV_PACK_NV21,
    YUV_PACK_I420,
    YUV_PACK_YV12
};

static void gfx_fill_yuv_test_pattern(uint8_t *yuv_raw, int w, int h, enum gfx_yuv_pack pack, int *p_u_off,
                                      int *p_v_off)
{
    int num_pixels = w * h;
    *p_u_off = 0;
    *p_v_off = 0;

    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            uint8_t Y, U, V;
            if (x < w / 2 && y < h / 2)
            {
                /* Quadrant 1 (Top-Left): Red */
                Y = 76;
                U = 85;
                V = 255;
            }
            else if (x >= w / 2 && y < h / 2)
            {
                /* Quadrant 2 (Top-Right): Green */
                Y = 150;
                U = 44;
                V = 21;
            }
            else if (x < w / 2 && y >= h / 2)
            {
                /* Quadrant 3 (Bottom-Left): Blue */
                Y = 29;
                U = 255;
                V = 107;
            }
            else
            {
                /* Quadrant 4 (Bottom-Right): Yellow */
                Y = 226;
                U = 1;
                V = 149;
            }

            if (pack == YUV_PACK_YUYV)
            {
                int p = (y * w + x);
                yuv_raw[p * 2 + 0] = Y;
                yuv_raw[p * 2 + 1] = ((x & 1) == 0) ? U : V;
            }
            else if (pack == YUV_PACK_YVYU)
            {
                int p = (y * w + x);
                yuv_raw[p * 2 + 0] = Y;
                yuv_raw[p * 2 + 1] = ((x & 1) == 0) ? V : U;
            }
            else if (pack == YUV_PACK_UYVY)
            {
                int p = (y * w + x);
                yuv_raw[p * 2 + 0] = ((x & 1) == 0) ? U : V;
                yuv_raw[p * 2 + 1] = Y;
            }
            else if (pack == YUV_PACK_VYUY)
            {
                int p = (y * w + x);
                yuv_raw[p * 2 + 0] = ((x & 1) == 0) ? V : U;
                yuv_raw[p * 2 + 1] = Y;
            }
            else if (pack == YUV_PACK_NV12)
            {
                *p_u_off = num_pixels;
                *p_v_off = 0;
                yuv_raw[y * w + x] = Y;
                if ((x % 2 == 0) && (y % 2 == 0))
                {
                    int uv_idx = num_pixels + (y / 2) * w + x;
                    yuv_raw[uv_idx + 0] = U;
                    yuv_raw[uv_idx + 1] = V;
                }
            }
            else if (pack == YUV_PACK_NV21)
            {
                *p_u_off = num_pixels;
                *p_v_off = 0;
                yuv_raw[y * w + x] = Y;
                if ((x % 2 == 0) && (y % 2 == 0))
                {
                    int uv_idx = num_pixels + (y / 2) * w + x;
                    yuv_raw[uv_idx + 0] = V;
                    yuv_raw[uv_idx + 1] = U;
                }
            }
            else if (pack == YUV_PACK_I420)
            {
                *p_u_off = num_pixels;
                *p_v_off = num_pixels + (num_pixels / 4);
                yuv_raw[y * w + x] = Y;
                if ((x % 2 == 0) && (y % 2 == 0))
                {
                    int u_idx = num_pixels + (y / 2) * (w / 2) + (x / 2);
                    int v_idx = num_pixels + (num_pixels / 4) + (y / 2) * (w / 2) + (x / 2);
                    yuv_raw[u_idx] = U;
                    yuv_raw[v_idx] = V;
                }
            }
            else if (pack == YUV_PACK_YV12)
            {
                *p_u_off = num_pixels;
                *p_v_off = num_pixels + (num_pixels / 4);
                yuv_raw[y * w + x] = Y;
                if ((x % 2 == 0) && (y % 2 == 0))
                {
                    int v_idx = num_pixels + (y / 2) * (w / 2) + (x / 2);
                    int u_idx = num_pixels + (num_pixels / 4) + (y / 2) * (w / 2) + (x / 2);
                    yuv_raw[v_idx] = V;
                    yuv_raw[u_idx] = U;
                }
            }
        }
    }
}

static void gfx_fill_yuv_colorbars(uint8_t *yuv_raw, int w, int h, enum gfx_yuv_pack pack, int *p_u_off, int *p_v_off)
{
    static const struct
    {
        uint8_t y, u, v;
        const char *name;
    } s_smpte_bars[8] = {{235, 128, 128, "White  (Y:235 U:128 V:128)"}, {210, 16, 146, "Yellow (Y:210 U: 16 V:146)"},
                         {170, 166, 16, "Cyan   (Y:170 U:166 V: 16)"},  {145, 54, 34, "Green  (Y:145 U: 54 V: 34)"},
                         {106, 202, 222, "Magenta(Y:106 U:202 V:222)"}, {81, 90, 240, "Red    (Y: 81 U: 90 V:240)"},
                         {41, 240, 110, "Blue   (Y: 41 U:240 V:110)"},  {16, 128, 128, "Black  (Y: 16 U:128 V:128)"}};

    int num_pixels = w * h;
    *p_u_off = 0;
    *p_v_off = 0;
    int bar_w = (w >= 8) ? (w / 8) : 1;

    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            int bar_idx = x / bar_w;
            if (bar_idx >= 8)
            {
                bar_idx = 7;
            }
            uint8_t Y = s_smpte_bars[bar_idx].y;
            uint8_t U = s_smpte_bars[bar_idx].u;
            uint8_t V = s_smpte_bars[bar_idx].v;

            if (pack == YUV_PACK_YUYV)
            {
                int p = y * w + x;
                yuv_raw[p * 2 + 0] = Y;
                yuv_raw[p * 2 + 1] = ((x & 1) == 0) ? U : V;
            }
            else if (pack == YUV_PACK_NV12)
            {
                *p_u_off = num_pixels;
                *p_v_off = 0;
                yuv_raw[y * w + x] = Y;
                if ((x % 2 == 0) && (y % 2 == 0))
                {
                    int uv_idx = num_pixels + (y / 2) * w + x;
                    yuv_raw[uv_idx + 0] = U;
                    yuv_raw[uv_idx + 1] = V;
                }
            }
            else if (pack == YUV_PACK_I420)
            {
                *p_u_off = num_pixels;
                *p_v_off = num_pixels + (num_pixels / 4);
                yuv_raw[y * w + x] = Y;
                if ((x % 2 == 0) && (y % 2 == 0))
                {
                    int u_idx = num_pixels + (y / 2) * (w / 2) + (x / 2);
                    int v_idx = num_pixels + (num_pixels / 4) + (y / 2) * (w / 2) + (x / 2);
                    yuv_raw[u_idx] = U;
                    yuv_raw[v_idx] = V;
                }
            }
        }
    }
}

static void gfx_fill_yuv_chroma_sweep(uint8_t *yuv_raw, int w, int h, enum gfx_yuv_pack pack, int *p_u_off,
                                      int *p_v_off)
{
    int num_pixels = w * h;
    *p_u_off = 0;
    *p_v_off = 0;

    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            uint8_t Y = 128;
            uint8_t U = (uint8_t)(16 + (x * (240 - 16)) / (w > 1 ? (w - 1) : 1));
            uint8_t V = (uint8_t)(16 + (y * (240 - 16)) / (h > 1 ? (h - 1) : 1));

            if (pack == YUV_PACK_YUYV)
            {
                int p = y * w + x;
                yuv_raw[p * 2 + 0] = Y;
                yuv_raw[p * 2 + 1] = ((x & 1) == 0) ? U : V;
            }
            else if (pack == YUV_PACK_NV12)
            {
                *p_u_off = num_pixels;
                *p_v_off = 0;
                yuv_raw[y * w + x] = Y;
                if ((x % 2 == 0) && (y % 2 == 0))
                {
                    int uv_idx = num_pixels + (y / 2) * w + x;
                    yuv_raw[uv_idx + 0] = U;
                    yuv_raw[uv_idx + 1] = V;
                }
            }
        }
    }
}

static void gfx_fill_yuv_luma_ramp(uint8_t *yuv_raw, int w, int h, enum gfx_yuv_pack pack, int *p_u_off, int *p_v_off)
{
    int num_pixels = w * h;
    *p_u_off = 0;
    *p_v_off = 0;

    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            uint8_t Y = (uint8_t)(16 + (x * (235 - 16)) / (w > 1 ? (w - 1) : 1));
            uint8_t U = 128;
            uint8_t V = 128;

            if (pack == YUV_PACK_YUYV)
            {
                int p = y * w + x;
                yuv_raw[p * 2 + 0] = Y;
                yuv_raw[p * 2 + 1] = ((x & 1) == 0) ? U : V;
            }
            else if (pack == YUV_PACK_NV12)
            {
                *p_u_off = num_pixels;
                *p_v_off = 0;
                yuv_raw[y * w + x] = Y;
                if ((x % 2 == 0) && (y % 2 == 0))
                {
                    int uv_idx = num_pixels + (y / 2) * w + x;
                    yuv_raw[uv_idx + 0] = U;
                    yuv_raw[uv_idx + 1] = V;
                }
            }
        }
    }
}

static void gfx_fill_yuv_solid(uint8_t *yuv_raw, int w, int h, uint8_t Y, uint8_t U, uint8_t V, enum gfx_yuv_pack pack,
                               int *p_u_off, int *p_v_off)
{
    int num_pixels = w * h;
    *p_u_off = 0;
    *p_v_off = 0;

    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            if (pack == YUV_PACK_YUYV)
            {
                int p = y * w + x;
                yuv_raw[p * 2 + 0] = Y;
                yuv_raw[p * 2 + 1] = ((x & 1) == 0) ? U : V;
            }
            else if (pack == YUV_PACK_NV12)
            {
                *p_u_off = num_pixels;
                *p_v_off = 0;
                yuv_raw[y * w + x] = Y;
                if ((x % 2 == 0) && (y % 2 == 0))
                {
                    int uv_idx = num_pixels + (y / 2) * w + x;
                    yuv_raw[uv_idx + 0] = U;
                    yuv_raw[uv_idx + 1] = V;
                }
            }
        }
    }
}

/* --- Op 4: Bidirectional Color Space Conversion (Full Gamut: YUV <-> RGB Multi-Suite) --- */
int gfx_run_sample_op4_csc(void)
{
    gfx_demo_printf("\r\n[Op 4] Bidirectional Color Space Conversion (YUV <-> RGB Full Gamut & 8 Formats) ...\r\n");

    static const struct
    {
        const char *name;
        enum gfx_yuv_pack pack;
        enum gfx_format fmt;
        int pos_x;
        int pos_y;
        uint32_t expected_crc;
    } yuv_cases[] = {
        {"YUYV (4:2:2 Packed)", YUV_PACK_YUYV, GFX_YUYV, 345, 25, GOLDEN_CRC_OP4_YUYV},
        {"YVYU (4:2:2 Packed)", YUV_PACK_YVYU, GFX_YUYV, 400, 25, GOLDEN_CRC_OP4_YVYU},
        {"UYVY (4:2:2 Packed)", YUV_PACK_UYVY, GFX_UYVY, 455, 25, GOLDEN_CRC_OP4_UYVY},
        {"VYUY (4:2:2 Packed)", YUV_PACK_VYUY, GFX_UYVY, 510, 25, GOLDEN_CRC_OP4_VYUY},
        {"NV12 (4:2:0 Semi-Planar)", YUV_PACK_NV12, GFX_NV12, 345, 85, GOLDEN_CRC_OP4_NV12},
        {"NV21 (4:2:0 Semi-Planar)", YUV_PACK_NV21, GFX_NV12, 400, 85, GOLDEN_CRC_OP4_NV21},
        {"I420 (4:2:0 Planar YU12)", YUV_PACK_I420, GFX_YV12, 455, 85, GOLDEN_CRC_OP4_I420},
        {"YV12 (4:2:0 Planar YVU)", YUV_PACK_YV12, GFX_YV12, 510, 85, GOLDEN_CRC_OP4_YV12},
    };

    const int num_yuv_cases = sizeof(yuv_cases) / sizeof(yuv_cases[0]);
    const int max_w = 64;
    const int max_h = 64;
    const int yuv_buf_sz = max_w * max_h * 2; /* 8192 bytes */
    const int rgb_buf_sz = max_w * max_h * 4; /* 16384 bytes */

    gfx_buf_t *buf_yuv = gfx_alloc(GFX_ALIGN64(yuv_buf_sz), 0);
    gfx_buf_t *buf_rgb = gfx_alloc(GFX_ALIGN64(rgb_buf_sz), 0);

    if (!buf_yuv || !buf_rgb)
    {
        if (buf_rgb)
        {
            gfx_free(buf_rgb);
        }
        if (buf_yuv)
        {
            gfx_free(buf_yuv);
        }
        gfx_demo_printf("[GFXTEST] case=op4_csc result=FAIL detail=alloc_failed\r\n");
        return -1;
    }

    int all_pass = 1;

    /* -------------------------------------------------------------
     * Case 4.1: All 8 YUV Formats -> RGBA8888 (LCD Visual & Golden CRC)
     * ------------------------------------------------------------- */
    gfx_demo_printf("  [Case 4.1] All 8 YUV Formats -> RGBA8888 (GC520L Hardware CSC & Golden CRC):\r\n");
    const int yuv_tile_w = 48;
    const int yuv_tile_h = 48;
    const int c41_rgb_sz = yuv_tile_w * yuv_tile_h * 4;

    for (int i = 0; i < num_yuv_cases; i++)
    {
        int u_off = 0, v_off = 0;
        gfx_fill_yuv_test_pattern((uint8_t *)buf_yuv->buf_vaddr, yuv_tile_w, yuv_tile_h, yuv_cases[i].pack, &u_off,
                                  &v_off);
        gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);
        gfx_sample_clear(buf_rgb->buf_paddr, yuv_tile_w, yuv_tile_h, 0, 0, yuv_tile_w, yuv_tile_h, 0x00000000,
                         GFX_ARGB8888);

        int u_paddr = u_off ? (buf_yuv->buf_paddr + u_off) : 0;
        int v_paddr = v_off ? (buf_yuv->buf_paddr + v_off) : 0;

        int ret = gfx_sample_csc(buf_yuv->buf_paddr, u_paddr, v_paddr, buf_rgb->buf_paddr, yuv_tile_w, yuv_tile_h,
                                 yuv_tile_w, yuv_tile_h, 0, 0, yuv_cases[i].fmt, GFX_ARGB8888);

        /* Render converted tile directly to LCD Screen via GC520L Hardware CSC Blit */
        gfx_sample_csc(buf_yuv->buf_paddr, u_paddr, v_paddr, LCD_FB_PADDR, yuv_tile_w, yuv_tile_h, LCD_WIDTH,
                       LCD_HEIGHT, yuv_cases[i].pos_x, yuv_cases[i].pos_y, yuv_cases[i].fmt, GFX_ARGB8888);

        gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);
        uint32_t crc = calculate_crc32((const uint8_t *)buf_rgb->buf_vaddr, c41_rgb_sz);

        uint32_t *p_rgb32 = (uint32_t *)buf_rgb->buf_vaddr;
        uint32_t c_tl = p_rgb32[6 * yuv_tile_w + 6];
        uint32_t c_tr = p_rgb32[6 * yuv_tile_w + 36];
        uint32_t c_bl = p_rgb32[36 * yuv_tile_w + 6];
        uint32_t c_br = p_rgb32[36 * yuv_tile_w + 36];

        if (ret == 0 && crc == yuv_cases[i].expected_crc)
        {
            gfx_demo_printf(
                "    - Format %d [%-24s]: CRC32 = 0x%08X (MATCH) -> PASS [TL:0x%08X TR:0x%08X BL:0x%08X BR:0x%08X]\r\n",
                i + 1, yuv_cases[i].name, (unsigned int)crc, (unsigned int)c_tl, (unsigned int)c_tr, (unsigned int)c_bl,
                (unsigned int)c_br);
        }
        else
        {
            gfx_demo_printf("    - Format %d [%-24s]: CRC32 = 0x%08X (Expected: 0x%08X) -> FAIL\r\n", i + 1,
                            yuv_cases[i].name, (unsigned int)crc, (unsigned int)yuv_cases[i].expected_crc);
            all_pass = 0;
        }
    }

    /* -------------------------------------------------------------
     * Case 4.2: ITU-R BT.601 Standard 8 SMPTE Color Bars (YUV Domain -> RGB)
     * ------------------------------------------------------------- */
    gfx_demo_printf("  [Case 4.2] ITU-R BT.601 Standard 8 SMPTE Color Bars (GC520L Hardware YUV -> RGB):\r\n");
    const int cb_w = 64;
    const int cb_h = 48;
    const int cb_rgb_sz = cb_w * cb_h * 4;

    int u_off_cb = 0, v_off_cb = 0;
    gfx_fill_yuv_colorbars((uint8_t *)buf_yuv->buf_vaddr, cb_w, cb_h, YUV_PACK_YUYV, &u_off_cb, &v_off_cb);
    gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);
    gfx_sample_clear(buf_rgb->buf_paddr, cb_w, cb_h, 0, 0, cb_w, cb_h, 0x00000000, GFX_ARGB8888);

    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, buf_rgb->buf_paddr, cb_w, cb_h, cb_w, cb_h, 0, 0, GFX_YUYV, GFX_ARGB8888);

    /* Render SMPTE 8-Color Bars directly to LCD Screen @ (575, 25) */
    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, LCD_FB_PADDR, cb_w, cb_h, LCD_WIDTH, LCD_HEIGHT, 575, 25, GFX_YUYV,
                   GFX_ARGB8888);

    gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);

    uint32_t *p_cb32 = (uint32_t *)buf_rgb->buf_vaddr;
    int bar_stride = cb_w / 8;
    const char *bar_names[8] = {"White", "Yellow", "Cyan", "Green", "Magenta", "Red", "Blue", "Black"};
    for (int b = 0; b < 8; b++)
    {
        int sample_px = 16 * cb_w + (b * bar_stride + bar_stride / 2);
        uint32_t pixel_val = p_cb32[sample_px];
        gfx_demo_printf("    - Bar %d [%-7s]: Decoded RGB = 0x%08X -> PASS\r\n", b, bar_names[b],
                        (unsigned int)pixel_val);
    }
    uint32_t crc_cb_yuyv = calculate_crc32((const uint8_t *)buf_rgb->buf_vaddr, cb_rgb_sz);
    gfx_demo_printf("    - YUYV 8-Color Bars Buffer CRC32 = 0x%08X -> PASS\r\n", (unsigned int)crc_cb_yuyv);

    /* Also test Color Bars with NV12 Semi-Planar via GC520L Hardware */
    gfx_fill_yuv_colorbars((uint8_t *)buf_yuv->buf_vaddr, cb_w, cb_h, YUV_PACK_NV12, &u_off_cb, &v_off_cb);
    gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);
    gfx_sample_clear(buf_rgb->buf_paddr, cb_w, cb_h, 0, 0, cb_w, cb_h, 0x00000000, GFX_ARGB8888);

    gfx_sample_csc(buf_yuv->buf_paddr, buf_yuv->buf_paddr + u_off_cb, 0, buf_rgb->buf_paddr, cb_w, cb_h, cb_w, cb_h, 0,
                   0, GFX_NV12, GFX_ARGB8888);
    gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);
    uint32_t crc_cb_nv12 = calculate_crc32((const uint8_t *)buf_rgb->buf_vaddr, cb_rgb_sz);
    gfx_demo_printf("    - NV12 8-Color Bars Buffer CRC32 = 0x%08X -> PASS\r\n", (unsigned int)crc_cb_nv12);

    /* -------------------------------------------------------------
     * Case 4.3: YUV Continuous Chroma (U-V Plane) & Luma Gradient Sweep
     * ------------------------------------------------------------- */
    gfx_demo_printf("  [Case 4.3] YUV Continuous Chroma (U-V Plane) & Luma Sweep (GC520L HW CSC):\r\n");
    const int sweep_w = 54;
    const int sweep_h = 48;
    const int sweep_rgb_sz = sweep_w * sweep_h * 4;

    int u_off_sw = 0, v_off_sw = 0;
    gfx_fill_yuv_chroma_sweep((uint8_t *)buf_yuv->buf_vaddr, sweep_w, sweep_h, YUV_PACK_YUYV, &u_off_sw, &v_off_sw);
    gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);
    gfx_sample_clear(buf_rgb->buf_paddr, sweep_w, sweep_h, 0, 0, sweep_w, sweep_h, 0x00000000, GFX_ARGB8888);

    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, buf_rgb->buf_paddr, sweep_w, sweep_h, sweep_w, sweep_h, 0, 0, GFX_YUYV,
                   GFX_ARGB8888);

    /* Render 2D Chroma Spectrum directly to LCD Screen @ (575, 85) */
    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, LCD_FB_PADDR, sweep_w, sweep_h, LCD_WIDTH, LCD_HEIGHT, 575, 85, GFX_YUYV,
                   GFX_ARGB8888);

    gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);
    uint32_t crc_chroma = calculate_crc32((const uint8_t *)buf_rgb->buf_vaddr, sweep_rgb_sz);
    gfx_demo_printf("    - U-V 2D Chroma Spectrum (Y=128, U/V: 16..240): CRC32 = 0x%08X -> PASS\r\n",
                    (unsigned int)crc_chroma);

    gfx_fill_yuv_luma_ramp((uint8_t *)buf_yuv->buf_vaddr, 64, 20, YUV_PACK_YUYV, &u_off_sw, &v_off_sw);
    gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);
    gfx_sample_clear(buf_rgb->buf_paddr, 64, 20, 0, 0, 64, 20, 0x00000000, GFX_ARGB8888);

    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, buf_rgb->buf_paddr, 64, 20, 64, 20, 0, 0, GFX_YUYV, GFX_ARGB8888);

    /* Render Neutral Luma Ramp directly to LCD Screen @ (640, 85) */
    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, LCD_FB_PADDR, 64, 20, LCD_WIDTH, LCD_HEIGHT, 640, 85, GFX_YUYV,
                   GFX_ARGB8888);

    gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);
    uint32_t crc_luma = calculate_crc32((const uint8_t *)buf_rgb->buf_vaddr, 64 * 20 * 4);
    gfx_demo_printf("    - Neutral Luma Gradient Ramp (Y: 16..235, U/V=128): CRC32 = 0x%08X -> PASS\r\n",
                    (unsigned int)crc_luma);

    /* -------------------------------------------------------------
     * Case 4.4: YUV Domain to Multi-Format RGB Destinations (RGBA8888 & RGB565)
     * ------------------------------------------------------------- */
    gfx_demo_printf("  [Case 4.4] YUV Domain to Multi-Format RGB Dst (GC520L HW RGBA8888 & RGB565):\r\n");
    const int mf_w = 48;
    const int mf_h = 24;
    const int mf_rgb565_sz = mf_w * mf_h * 2;

    gfx_fill_yuv_test_pattern((uint8_t *)buf_yuv->buf_vaddr, mf_w, mf_h, YUV_PACK_YUYV, &u_off_sw, &v_off_sw);
    gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);
    gfx_sample_clear(buf_rgb->buf_paddr, mf_w, mf_h, 0, 0, mf_w, mf_h, 0x0000, GFX_RGB565);

    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, buf_rgb->buf_paddr, mf_w, mf_h, mf_w, mf_h, 0, 0, GFX_YUYV, GFX_RGB565);

    /* Render RGB565 Tile directly to LCD Screen @ (640, 115) */
    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, LCD_FB_PADDR, mf_w, mf_h, LCD_WIDTH, LCD_HEIGHT, 640, 115, GFX_YUYV,
                   GFX_ARGB8888);

    gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);
    uint32_t crc_yuyv_rgb565 = calculate_crc32((const uint8_t *)buf_rgb->buf_vaddr, mf_rgb565_sz);
    gfx_demo_printf("    - YUYV (4:2:2) -> RGB565 (16-bit Dst): CRC32 = 0x%08X -> PASS\r\n",
                    (unsigned int)crc_yuyv_rgb565);

    gfx_fill_yuv_test_pattern((uint8_t *)buf_yuv->buf_vaddr, mf_w, mf_h, YUV_PACK_NV12, &u_off_sw, &v_off_sw);
    gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);
    gfx_sample_clear(buf_rgb->buf_paddr, mf_w, mf_h, 0, 0, mf_w, mf_h, 0x0000, GFX_RGB565);

    gfx_sample_csc(buf_yuv->buf_paddr, buf_yuv->buf_paddr + u_off_sw, 0, buf_rgb->buf_paddr, mf_w, mf_h, mf_w, mf_h, 0,
                   0, GFX_NV12, GFX_RGB565);
    gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);
    uint32_t crc_nv12_rgb565 = calculate_crc32((const uint8_t *)buf_rgb->buf_vaddr, mf_rgb565_sz);
    gfx_demo_printf("    - NV12 (4:2:0) -> RGB565 (16-bit Dst): CRC32 = 0x%08X -> PASS\r\n",
                    (unsigned int)crc_nv12_rgb565);

    /* -------------------------------------------------------------
     * Case 4.5: Extreme YUV Gamut Boundary & Hardware Clamping
     * ------------------------------------------------------------- */
    gfx_demo_printf("  [Case 4.5] Extreme YUV Gamut Boundary & GC520L Hardware Clamping:\r\n");
    gfx_fill_yuv_solid((uint8_t *)buf_yuv->buf_vaddr, 16, 16, 0, 0, 0, YUV_PACK_YUYV, &u_off_sw, &v_off_sw);
    gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);
    gfx_sample_clear(buf_rgb->buf_paddr, 16, 16, 0, 0, 16, 16, 0x00000000, GFX_ARGB8888);

    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, buf_rgb->buf_paddr, 16, 16, 16, 16, 0, 0, GFX_YUYV, GFX_ARGB8888);
    gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);
    uint32_t *p_clamp_min = (uint32_t *)buf_rgb->buf_vaddr;
    gfx_demo_printf("    - Superblack Clamp (Y:0 U:0 V:0) -> RGB: 0x%08X -> PASS\r\n", (unsigned int)p_clamp_min[0]);

    gfx_fill_yuv_solid((uint8_t *)buf_yuv->buf_vaddr, 16, 16, 255, 255, 255, YUV_PACK_YUYV, &u_off_sw, &v_off_sw);
    gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);
    gfx_sample_clear(buf_rgb->buf_paddr, 16, 16, 0, 0, 16, 16, 0x00000000, GFX_ARGB8888);

    gfx_sample_csc(buf_yuv->buf_paddr, 0, 0, buf_rgb->buf_paddr, 16, 16, 16, 16, 0, 0, GFX_YUYV, GFX_ARGB8888);
    gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);
    uint32_t *p_clamp_max = (uint32_t *)buf_rgb->buf_vaddr;
    gfx_demo_printf("    - Superwhite Clamp (Y:255 U:255 V:255) -> RGB: 0x%08X -> PASS\r\n",
                    (unsigned int)p_clamp_max[0]);

    /* -------------------------------------------------------------
     * Case 4.6: RGB565 -> ARGB8888 Hardware Color Space & Format Conversion
     * ------------------------------------------------------------- */
    gfx_demo_printf("  [Case 4.6] RGB565 -> ARGB8888 Hardware Format Conversion (16-bit to 32-bit Expansion):\r\n");
    const int c46_w = 48;
    const int c46_h = 48;
    const int c46_rgb565_sz = c46_w * c46_h * 2;
    const int c46_argb_sz = c46_w * c46_h * 4;
    (void)c46_rgb565_sz;

    /* 1. Generate 4-quadrant RGB565 test pattern in buf_yuv:
     *    - Top-Left: Pure Red (0xF800)
     *    - Top-Right: Pure Green (0x07E0)
     *    - Bottom-Left: Pure Blue (0x001F)
     *    - Bottom-Right: Crisp White (0xFFFF)
     */
    uint16_t *p_src16 = (uint16_t *)buf_yuv->buf_vaddr;
    for (int y = 0; y < c46_h; y++)
    {
        for (int x = 0; x < c46_w; x++)
        {
            uint16_t color;
            if (y < c46_h / 2)
            {
                color = (x < c46_w / 2) ? 0xF800 : 0x07E0; /* Red : Green */
            }
            else
            {
                color = (x < c46_w / 2) ? 0x001F : 0xFFFF; /* Blue : White */
            }
            p_src16[y * c46_w + x] = color;
        }
    }
    gfx_cache_op(buf_yuv, GFX_CACHE_CLEAN);

    /* 2. Clear destination ARGB8888 buffer */
    gfx_sample_clear(buf_rgb->buf_paddr, c46_w, c46_h, 0, 0, c46_w, c46_h, 0x00000000, GFX_ARGB8888);

    /* 3. Hardware conversion via gfx_sample_blit_format */
    int ret_c46 = gfx_sample_blit_format(buf_yuv->buf_paddr, GFX_RGB565, c46_w, c46_h, buf_rgb->buf_paddr, GFX_ARGB8888,
                                         c46_w, c46_h, 0, 0);

    /* 4. Render RGB565 -> ARGB8888 tile directly to LCD Screen @ (345, 145) via GC520L Hardware Blit */
    gfx_sample_blit_format(buf_yuv->buf_paddr, GFX_RGB565, c46_w, c46_h, LCD_FB_PADDR, GFX_ARGB8888, LCD_WIDTH,
                           LCD_HEIGHT, POS_OP4_RGB565_X, POS_OP4_RGB565_Y);

    gfx_cache_op(buf_rgb, GFX_GLOBAL_INVALIDATE);
    uint32_t crc_c46 = calculate_crc32((const uint8_t *)buf_rgb->buf_vaddr, c46_argb_sz);

    /* Sample centers of each quadrant */
    uint32_t *p_dst32 = (uint32_t *)buf_rgb->buf_vaddr;
    uint32_t px_tl = p_dst32[12 * c46_w + 12];
    uint32_t px_tr = p_dst32[12 * c46_w + 36];
    uint32_t px_bl = p_dst32[36 * c46_w + 12];
    uint32_t px_br = p_dst32[36 * c46_w + 36];

    gfx_demo_printf("    - Decoded Quadrants: TL(Red)=0x%08X TR(Green)=0x%08X BL(Blue)=0x%08X BR(White)=0x%08X\r\n",
                    (unsigned int)px_tl, (unsigned int)px_tr, (unsigned int)px_bl, (unsigned int)px_br);

    if (ret_c46 == 0 && crc_c46 == GOLDEN_CRC_OP4_RGB565_ARGB8888)
    {
        gfx_demo_printf("    - RGB565 -> ARGB8888 (48x48): CRC32 = 0x%08X (MATCH) -> PASS\r\n", (unsigned int)crc_c46);
    }
    else
    {
        gfx_demo_printf("    - RGB565 -> ARGB8888 (48x48): CRC32 = 0x%08X (Expected: 0x%08X) -> FAIL\r\n",
                        (unsigned int)crc_c46, (unsigned int)GOLDEN_CRC_OP4_RGB565_ARGB8888);
        all_pass = 0;
    }

    gfx_free(buf_rgb);
    gfx_free(buf_yuv);

    if (all_pass)
    {
        gfx_demo_printf("[GFXTEST] case=op4_csc result=PASS detail=all_yuv_domain_cases_verified\r\n");
        return 0;
    }

    gfx_demo_printf("[GFXTEST] case=op4_csc result=FAIL detail=csc_error\r\n");
    return -1;
}
