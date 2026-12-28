/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* --- Op 8: Global Alpha Modulation on LCD --- */
int gfx_run_sample_op8_global_alpha(gfx_buf_t *buf_src)
{
    (void)buf_src;
    gfx_demo_printf("\r\n[Op 8] Global Alpha Modulation (25/50/75/100 pct on LCD @ "
                    "x:%d, y:%d) ...\r\n",
                    POS_OP8_BAR1_X, POS_OP8_GALPHA_ROW_Y);

    gfx_buf_t *buf_galpha_s = gfx_alloc(GFX_ALIGN64(OP8_BAR_WIDTH * OP8_BAR_HEIGHT * 4), 0);
    gfx_buf_t *buf_galpha_d = gfx_alloc(GFX_ALIGN64(OP8_BAR_WIDTH * OP8_BAR_HEIGHT * 4), 0);
    if (!buf_galpha_s || !buf_galpha_d)
    {
        if (buf_galpha_d)
        {
            gfx_free(buf_galpha_d);
        }
        if (buf_galpha_s)
        {
            gfx_free(buf_galpha_s);
        }
        return -1;
    }

    uint32_t *sp = (uint32_t *)buf_galpha_s->buf_vaddr;
    uint32_t *dp = (uint32_t *)buf_galpha_d->buf_vaddr;
    for (int i = 0; i < OP8_BAR_WIDTH * OP8_BAR_HEIGHT; i++)
    {
        sp[i] = 0xFF06B6D4; /* Solid Cyan */
        dp[i] = 0xFF0F172A; /* Dark Slate base */
    }
    gfx_cache_op(buf_galpha_s, GFX_CACHE_CLEAN);
    gfx_cache_op(buf_galpha_d, GFX_CACHE_CLEAN);

    /* 1. Execute 50% blend in memory for CRC32 validation */
    int ret = gfx_sample_global_alpha(buf_galpha_s->buf_paddr, buf_galpha_d->buf_paddr, OP8_BAR_WIDTH, OP8_BAR_HEIGHT,
                                      OP8_BAR_WIDTH, OP8_BAR_HEIGHT, 0, 0, OP8_ALPHA_VAL_50PCT);
    gfx_cache_op(buf_galpha_d, GFX_GLOBAL_INVALIDATE);
    uint32_t crc = calculate_crc32((const uint8_t *)buf_galpha_d->buf_vaddr, OP8_BAR_WIDTH * OP8_BAR_HEIGHT * 4);

    /* 2. Draw 4 stepped transparency bars on LCD over checkered background */
    int bar_x_positions[4] = {POS_OP8_BAR1_X, POS_OP8_BAR2_X, POS_OP8_BAR3_X, POS_OP8_BAR4_X};
    uint8_t alpha_values[4] = {OP8_ALPHA_VAL_25PCT, OP8_ALPHA_VAL_50PCT, OP8_ALPHA_VAL_75PCT, OP8_ALPHA_VAL_100PCT};

    for (int b = 0; b < 4; b++)
    {
        int bx = bar_x_positions[b];
        for (int cy = 0; cy < OP8_BAR_HEIGHT; cy += 8)
        {
            for (int cx = 0; cx < OP8_BAR_WIDTH; cx += 8)
            {
                uint32_t c = (((cx / 8) + (cy / 8)) % 2 == 0) ? 0xFF1E293B : 0xFF334155;
                int r_w = (cx + 8 > OP8_BAR_WIDTH) ? (OP8_BAR_WIDTH - cx) : 8;
                int r_h = (cy + 8 > OP8_BAR_HEIGHT) ? (OP8_BAR_HEIGHT - cy) : 8;
                gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, bx + cx, POS_OP8_GALPHA_ROW_Y + cy, bx + cx + r_w,
                                 POS_OP8_GALPHA_ROW_Y + cy + r_h, c, GFX_ARGB8888);
            }
        }
        gfx_sample_global_alpha(buf_galpha_s->buf_paddr, LCD_FB_PADDR, OP8_BAR_WIDTH, OP8_BAR_HEIGHT, LCD_WIDTH,
                                LCD_HEIGHT, bx, POS_OP8_GALPHA_ROW_Y, alpha_values[b]);
    }

    /* Sample and inspect pixel values at row y=224 on Checker A (bx+4) and Checker B (bx+12) */
    {
        const uint32_t *fb = (const uint32_t *)LCD_FB_VADDR;
        int test_y = 224;
        gfx_demo_printf("  - Op 08 Sampled pixels @ row y=%d:\r\n", test_y);
        for (int b = 0; b < 4; b++)
        {
            int bx = bar_x_positions[b];
            uint32_t px_a = fb[test_y * LCD_WIDTH + (bx + 4)];
            uint32_t px_b = fb[test_y * LCD_WIDTH + (bx + 12)];
            uint8_t ra = (px_a >> 16) & 0xFF, ga = (px_a >> 8) & 0xFF, ba = px_a & 0xFF;
            uint8_t rb = (px_b >> 16) & 0xFF, gb = (px_b >> 8) & 0xFF, bb = px_b & 0xFF;
            gfx_demo_printf("    Bar %d (alpha=%3d): ChkA=(%3d,%3d,%3d) [0x%08X] | ChkB=(%3d,%3d,%3d) [0x%08X]\r\n", b,
                            alpha_values[b], (int)ra, (int)ga, (int)ba, (unsigned int)px_a, (int)rb, (int)gb, (int)bb,
                            (unsigned int)px_b);
        }
    }

    gfx_free(buf_galpha_d);
    gfx_free(buf_galpha_s);

    if (ret == 0 && crc == GOLDEN_CRC_OP8_GLOBAL_ALPHA)
    {
        gfx_demo_printf("  - Global Alpha CRC32 = 0x%08X (MATCH): SUCCESS\r\n", (unsigned int)crc);
        gfx_demo_printf("[GFXTEST] case=op8_global_alpha result=PASS detail=crc32=0x%08X\r\n", (unsigned int)crc);
        return 0;
    }

    gfx_demo_printf("  - Global Alpha CRC32 = 0x%08X (Expected: 0x%08X): FAIL\r\n", (unsigned int)crc,
                    (unsigned int)GOLDEN_CRC_OP8_GLOBAL_ALPHA);
    gfx_demo_printf("[GFXTEST] case=op8_global_alpha result=FAIL detail=crc_mismatch\r\n");

    return -1;
}
