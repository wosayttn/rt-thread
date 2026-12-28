/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

static uint32_t gc520l_premultiply(uint32_t argb)
{
    uint32_t a = (argb >> 24) & 0xFF;
    if (a == 0xFF)
    {
        return argb; /* fully opaque, no change */
    }
    if (a == 0x00)
    {
        return 0; /* fully transparent */
    }
    uint32_t r = (((argb >> 16) & 0xFF) * a + 127) / 255;
    uint32_t g = (((argb >> 8) & 0xFF) * a + 127) / 255;
    uint32_t b = (((argb >> 0) & 0xFF) * a + 127) / 255;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

int gfx_run_sample_op7_all_blend_modes(void)
{
    gfx_demo_printf(
        "\r\n[Op 7] Alpha Blending & Compositing Verification Suite (Porter-Duff, Additive & Flags) ...\r\n");
    int shape_w = 26;
    int shape_h = 26;
    gfx_buf_t *buf_blend_s = gfx_alloc(GFX_ALIGN64(shape_w * shape_h * 4), 0);
    gfx_buf_t *buf_blend_d = gfx_alloc(GFX_ALIGN64(OP7_BLEND_CARD_SIZE * OP7_BLEND_CARD_SIZE * 4), 0);
    if (!buf_blend_s || !buf_blend_d)
    {
        if (buf_blend_d)
        {
            gfx_free(buf_blend_d);
        }
        if (buf_blend_s)
        {
            gfx_free(buf_blend_s);
        }
        return -1;
    }

    struct
    {
        const char *mode_name;
        enum gfx_blend_func src_func;
        enum gfx_blend_func dst_func;
        int lcd_x, lcd_y;
        uint32_t src_color; /* straight-alpha ARGB (premultiplied before GPU if flag set) */
        uint32_t dst_color;
        int premul_src; /* 1 = premultiply src before GPU, 0 = use as-is */
        uint32_t expected_crc;
    } blend_modes[] = {
        /* === Row 1 (y: 255): Classical Porter-Duff Rules 1 ~ 4 === */
        {"CLEAR", GFX_ZERO, GFX_ZERO, POS_OP7_BLEND_COL1_X, POS_OP7_BLEND_ROW1_Y, 0x80F59E0BUL, 0xFF0000FFUL, 1,
         0x6B06A25EUL},
        {"SRC", GFX_ONE, GFX_ZERO, POS_OP7_BLEND_COL2_X, POS_OP7_BLEND_ROW1_Y, 0xFF00FFFFUL, 0xFFFFFF00UL, 0,
         0x49AC6A35UL},
        {"DST", GFX_ZERO, GFX_ONE, POS_OP7_BLEND_COL3_X, POS_OP7_BLEND_ROW1_Y, 0xFFFF0000UL, 0xFFFFFF00UL, 0,
         0x9812352DUL},
        {"SRC_OVER (Normal)", GFX_ONE, GFX_ONE_MINUS_SRC_ALPHA, POS_OP7_BLEND_COL4_X, POS_OP7_BLEND_ROW1_Y,
         0x80FFFF00UL, 0xFF0000FFUL, 1, 0x49E5135CUL},

        /* === Row 2 (y: 310): Classical Porter-Duff Rules 5 ~ 8 === */
        {"DST_OVER", GFX_ONE_MINUS_DST_ALPHA, GFX_ONE, POS_OP7_BLEND_COL1_X, POS_OP7_BLEND_ROW2_Y, 0x80FFFF00UL,
         0x800000FFUL, 1, 0x910B566AUL},
        {"SRC_IN (Masking)", GFX_DST_ALPHA, GFX_ZERO, POS_OP7_BLEND_COL2_X, POS_OP7_BLEND_ROW2_Y, 0xFF00FFFFUL,
         0x80FFFF00UL, 0, 0xF15CEF8CUL},
        {"DST_IN (Masking)", GFX_ZERO, GFX_SRC_ALPHA, POS_OP7_BLEND_COL3_X, POS_OP7_BLEND_ROW2_Y, 0x8006B6D4UL,
         0xFFF59E0BUL, 1, 0x7CD56039UL},
        {"SRC_OUT (Cutout)", GFX_ONE_MINUS_DST_ALPHA, GFX_ZERO, POS_OP7_BLEND_COL4_X, POS_OP7_BLEND_ROW2_Y,
         0x80F59E0BUL, 0x808B5CF6UL, 1, 0xCC3211B6UL},

        /* === Row 3 (y: 365): Classical Porter-Duff Rules 9 ~ 12 === */
        {"DST_OUT (Cutout)", GFX_ZERO, GFX_ONE_MINUS_SRC_ALPHA, POS_OP7_BLEND_COL1_X, POS_OP7_BLEND_ROW3_Y,
         0x80FF0000UL, 0xFFFFFF00UL, 1, 0xA7E8CE15UL},
        {"SRC_ATOP", GFX_DST_ALPHA, GFX_ONE_MINUS_SRC_ALPHA, POS_OP7_BLEND_COL2_X, POS_OP7_BLEND_ROW3_Y, 0x8010B981UL,
         0xFFF59E0BUL, 1, 0xDB885232UL},
        {"DST_ATOP", GFX_ONE_MINUS_DST_ALPHA, GFX_SRC_ALPHA, POS_OP7_BLEND_COL3_X, POS_OP7_BLEND_ROW3_Y, 0x8006B6D4UL,
         0x80F59E0BUL, 1, 0xF6EB0C0EUL},
        {"XOR", GFX_ONE_MINUS_DST_ALPHA, GFX_ONE_MINUS_SRC_ALPHA, POS_OP7_BLEND_COL4_X, POS_OP7_BLEND_ROW3_Y,
         0x80FFFF00UL, 0x800000FFUL, 1, 0xA569AA1BUL},

        /* === Row 4 (y: 420): Advanced Blending & Hardware Pipeline Flags === */
        {"ADD / PLUS (Glow)", GFX_ONE, GFX_ONE, POS_OP7_BLEND_COL1_X, POS_OP7_BLEND_ROW4_Y, 0x80FF0000UL, 0xFF0000FFUL,
         1, 0x6D614707UL},
        {"SRC_OVER (Premul)", GFX_ONE, GFX_ONE_MINUS_SRC_ALPHA, POS_OP7_BLEND_COL2_X, POS_OP7_BLEND_ROW4_Y,
         0x80800000UL, 0xFF0000FFUL, 0, 0x551DE7B7UL},
        {"PRE_MULTIPLIED_FLAG", (enum gfx_blend_func)(GFX_ONE | GFX_PRE_MULTIPLIED_ALPHA), GFX_ONE_MINUS_SRC_ALPHA,
         POS_OP7_BLEND_COL3_X, POS_OP7_BLEND_ROW4_Y, 0x80008000UL, 0xFF0000FFUL, 0, 0x268DDBC1UL},
        {"DEMULTIPLY_OUT_FLAG", (enum gfx_blend_func)(GFX_ONE | GFX_DEMULTIPLY_OUT_ALPHA), GFX_ONE_MINUS_SRC_ALPHA,
         POS_OP7_BLEND_COL4_X, POS_OP7_BLEND_ROW4_Y, 0x80000080UL, 0xFFFF0000UL, 0, 0x470C0FDDUL}};

    int overlap_w = 16;
    int all_blend_pass = 1;

    for (size_t m = 0; m < sizeof(blend_modes) / sizeof(blend_modes[0]); m++)
    {
        uint32_t *sp = (uint32_t *)buf_blend_s->buf_vaddr;
        uint32_t *dp = (uint32_t *)buf_blend_d->buf_vaddr;

        uint32_t fill_color =
            blend_modes[m].premul_src ? gc520l_premultiply(blend_modes[m].src_color) : blend_modes[m].src_color;
        for (int i = 0; i < shape_w * shape_h; i++)
        {
            sp[i] = fill_color;
        }
        for (int i = 0; i < OP7_BLEND_CARD_SIZE * OP7_BLEND_CARD_SIZE; i++)
        {
            dp[i] = 0xFF1E293B;
        }
        gfx_cache_op(buf_blend_s, GFX_CACHE_CLEAN);
        gfx_cache_op(buf_blend_d, GFX_CACHE_CLEAN);

        /* 1a. Base frame (42x42): Slate 0xFF1E293B */
        for (int y = 0; y < OP7_BLEND_CARD_SIZE; y++)
        {
            for (int x = 0; x < OP7_BLEND_CARD_SIZE; x++)
            {
                dp[y * OP7_BLEND_CARD_SIZE + x] = 0xFF1E293B;
            }
        }
        /* 1b. Fill Dst swatch across Left + Overlap (x: 3..28, y: 8..33) */
        for (int y = 8; y < 8 + shape_h; y++)
        {
            for (int x = 3; x < 3 + shape_w; x++)
            {
                dp[y * OP7_BLEND_CARD_SIZE + x] = blend_modes[m].dst_color;
            }
        }
        /* 1c. Fill Src swatch on Right Zone (x: 29..38, y: 8..33) with opaque display color */
        for (int y = 8; y < 8 + shape_h; y++)
        {
            for (int x = 29; x < 39; x++)
            {
                dp[y * OP7_BLEND_CARD_SIZE + x] = blend_modes[m].src_color | 0xFF000000UL;
            }
        }
        gfx_cache_op(buf_blend_d, GFX_CACHE_CLEAN);

        /* 1d. Execute GPU hardware blend specifically in the 16x26 Overlap Zone */
        int ret = gfx_sample_alpha_blend(buf_blend_s->buf_paddr, buf_blend_d->buf_paddr, overlap_w, shape_h,
                                         OP7_BLEND_CARD_SIZE, OP7_BLEND_CARD_SIZE, 13, 8, blend_modes[m].src_func,
                                         blend_modes[m].dst_func);

        gfx_cache_op(buf_blend_d, GFX_GLOBAL_INVALIDATE);
        uint32_t crc =
            calculate_crc32((const uint8_t *)buf_blend_d->buf_vaddr, OP7_BLEND_CARD_SIZE * OP7_BLEND_CARD_SIZE * 4);

        {
            uint32_t result_px = dp[8 * OP7_BLEND_CARD_SIZE + 13];
            uint32_t dst_under = dp[8 * OP7_BLEND_CARD_SIZE + 3];
            uint32_t src_under = dp[8 * OP7_BLEND_CARD_SIZE + 30];
            gfx_demo_printf("  [DBG] Mode %2d [%-19s]: Dst=0x%08X Blend=0x%08X Src=0x%08X\r\n", (int)m + 1,
                            blend_modes[m].mode_name, (unsigned int)dst_under, (unsigned int)result_px,
                            (unsigned int)src_under);
        }

        /* 2. Direct BitBLT the verified 3-Zone Card directly to LCD Screen */
        gfx_sample_direct_blit(buf_blend_d->buf_paddr, LCD_FB_PADDR, OP7_BLEND_CARD_SIZE, OP7_BLEND_CARD_SIZE,
                               LCD_WIDTH, LCD_HEIGHT, blend_modes[m].lcd_x, blend_modes[m].lcd_y, GFX_ARGB8888);

        if (ret == 0 && crc == blend_modes[m].expected_crc)
        {
            gfx_demo_printf("  - Mode %2d [%-19s]: CRC32 = 0x%08X (MATCH) -> PASS\r\n", (int)m + 1,
                            blend_modes[m].mode_name, (unsigned int)crc);
        }
        else
        {
            gfx_demo_printf("  - Mode %2d [%-19s]: CRC32 = 0x%08X (Expected: 0x%08X) -> FAIL\r\n", (int)m + 1,
                            blend_modes[m].mode_name, (unsigned int)crc, (unsigned int)blend_modes[m].expected_crc);
            all_blend_pass = 0;
        }
    }

    gfx_free(buf_blend_d);
    gfx_free(buf_blend_s);

    if (all_blend_pass)
    {
        gfx_demo_printf("[GFXTEST] case=op7_all_blend_modes result=PASS "
                        "detail=all_16_modes_verified\r\n");
        return 0;
    }

    gfx_demo_printf("[GFXTEST] case=op7_all_blend_modes result=FAIL detail=mode_failure\r\n");
    return -1;
}
