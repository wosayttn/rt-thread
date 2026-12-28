/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* --- Op 2: Fast Clear & Visual Color Palette on LCD --- */
int gfx_run_sample_op2_clear(void)
{
    gfx_demo_printf("\r\n[Op 2] Fast Surface Clear (Solid Color Palette on LCD) ...\r\n");
    /* Render 6 Color Swatches on Screen Row 1 & Row 2 */
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, SWATCH_COL1_LEFT, SWATCH_ROW1_TOP, SWATCH_COL1_RIGHT,
                     SWATCH_ROW1_BOTTOM, COLOR_SWATCH_RED, GFX_ARGB8888);
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, SWATCH_COL2_LEFT, SWATCH_ROW1_TOP, SWATCH_COL2_RIGHT,
                     SWATCH_ROW1_BOTTOM, COLOR_SWATCH_GREEN, GFX_ARGB8888);
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, SWATCH_COL3_LEFT, SWATCH_ROW1_TOP, SWATCH_COL3_RIGHT,
                     SWATCH_ROW1_BOTTOM, COLOR_SWATCH_BLUE, GFX_ARGB8888);
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, SWATCH_COL1_LEFT, SWATCH_ROW2_TOP, SWATCH_COL1_RIGHT,
                     SWATCH_ROW2_BOTTOM, COLOR_SWATCH_AMBER, GFX_ARGB8888);
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, SWATCH_COL2_LEFT, SWATCH_ROW2_TOP, SWATCH_COL2_RIGHT,
                     SWATCH_ROW2_BOTTOM, COLOR_SWATCH_CYAN, GFX_ARGB8888);
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, SWATCH_COL3_LEFT, SWATCH_ROW2_TOP, SWATCH_COL3_RIGHT,
                     SWATCH_ROW2_BOTTOM, COLOR_SWATCH_PURPLE, GFX_ARGB8888);

    gfx_buf_t *buf_clear = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
    if (!buf_clear)
    {
        return -1;
    }

    int ret = gfx_sample_clear(buf_clear->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H,
                               COLOR_SOLID_BLUE, GFX_ARGB8888);
    gfx_cache_op(buf_clear, GFX_GLOBAL_INVALIDATE);
    uint32_t crc = calculate_crc32((const uint8_t *)buf_clear->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);
    if (ret != 0 || crc != GOLDEN_CRC_OP2_CLEAR)
    {
        gfx_demo_printf("  - Solid Blue Fill CRC32 = 0x%08X (Expected: 0x%08X): FAIL\r\n", (unsigned int)crc,
                        (unsigned int)GOLDEN_CRC_OP2_CLEAR);
        gfx_demo_printf("[GFXTEST] case=op2_clear result=FAIL detail=crc_mismatch\r\n");
        gfx_free(buf_clear);
        return -1;
    }

    gfx_demo_printf("  - Solid Blue Fill CRC32 = 0x%08X (MATCH): SUCCESS\r\n", (unsigned int)crc);
    gfx_demo_printf("[GFXTEST] case=op2_clear result=PASS detail=crc32=0x%08X\r\n", (unsigned int)crc);

    /* Sub-test: Op 2 Tile 7 - Checkerboard Background with 4-Level Alpha Blended Fills (25%, 50%, 75%, 100%) */
    uint32_t *p_words = (uint32_t *)buf_clear->buf_vaddr;
    for (int y = 0; y < SAMPLE_TILE_H; y++)
    {
        for (int x = 0; x < SAMPLE_TILE_W; x++)
        {
            int check = ((x / 8) + (y / 8)) & 1;
            p_words[y * SAMPLE_TILE_W + x] = check ? CHECK_COLOR_LIGHT : CHECK_COLOR_DARK;
        }
    }
    gfx_cache_op(buf_clear, GFX_CACHE_CLEAN);

    static const struct
    {
        int l, r;
        uint8_t alpha;
        const char *pct;
    } s_alpha_levels[4] = {
        {0, 16, 64, "25%"},
        {16, 32, 128, "50%"},
        {32, 48, 192, "75%"},
        {48, 64, 255, "100%"},
    };

    int all_alpha_ok = 1;
    for (int i = 0; i < 4; i++)
    {
        int r =
            gfx_sample_clear2(buf_clear->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H, s_alpha_levels[i].l, 0,
                              s_alpha_levels[i].r, SAMPLE_TILE_H, 0xFF00FF00, s_alpha_levels[i].alpha, GFX_ARGB8888);
        if (r != 0)
        {
            all_alpha_ok = 0;
            break;
        }
    }
    gfx_cache_op(buf_clear, GFX_GLOBAL_INVALIDATE);

    if (all_alpha_ok)
    {
        uint32_t alpha_crc = calculate_crc32((const uint8_t *)buf_clear->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);

        /* Blit 64x64 Tile 7 to LCD Framebuffer @ (POS_OP2_ALPHA_X, POS_OP2_ALPHA_Y) */
        gfx_sample_direct_blit(buf_clear->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH, LCD_HEIGHT,
                               POS_OP2_ALPHA_X, POS_OP2_ALPHA_Y, GFX_ARGB8888);

        gfx_demo_printf("  - Op 2 Tile 7 (Checkerboard + 4-Level Alpha Fill @ x:%d, y:%d):\r\n", POS_OP2_ALPHA_X,
                        POS_OP2_ALPHA_Y);
        gfx_demo_printf("    Col 0 ( 25 pct): 0x%08X (Dark) / 0x%08X (Light)\r\n",
                        (unsigned int)p_words[4 * SAMPLE_TILE_W + 4], (unsigned int)p_words[4 * SAMPLE_TILE_W + 12]);
        gfx_demo_printf("    Col 1 ( 50 pct): 0x%08X (Dark) / 0x%08X (Light)\r\n",
                        (unsigned int)p_words[4 * SAMPLE_TILE_W + 20], (unsigned int)p_words[4 * SAMPLE_TILE_W + 28]);
        gfx_demo_printf("    Col 2 ( 75 pct): 0x%08X (Dark) / 0x%08X (Light)\r\n",
                        (unsigned int)p_words[4 * SAMPLE_TILE_W + 36], (unsigned int)p_words[4 * SAMPLE_TILE_W + 44]);
        gfx_demo_printf("    Col 3 (100 pct): 0x%08X (Dark) / 0x%08X (Light)\r\n",
                        (unsigned int)p_words[4 * SAMPLE_TILE_W + 52], (unsigned int)p_words[4 * SAMPLE_TILE_W + 60]);
        gfx_demo_printf("    Tile 7 CRC32 = 0x%08X\r\n", (unsigned int)alpha_crc);

        if (alpha_crc == GOLDEN_CRC_OP2_FILL_GLOBAL_ALPHA)
        {
            gfx_demo_printf("[GFXTEST] case=op2_fill_global_alpha result=PASS detail=crc32=0x%08X\r\n",
                            (unsigned int)alpha_crc);
            gfx_free(buf_clear);
            return 0;
        }

        gfx_demo_printf("[GFXTEST] case=op2_fill_global_alpha result=FAIL detail=crc_mismatch\r\n");
        gfx_free(buf_clear);
        return -1;
    }

    gfx_demo_printf("[GFXTEST] case=op2_fill_global_alpha result=FAIL detail=fill_failed\r\n");
    gfx_free(buf_clear);
    return -1;
}
