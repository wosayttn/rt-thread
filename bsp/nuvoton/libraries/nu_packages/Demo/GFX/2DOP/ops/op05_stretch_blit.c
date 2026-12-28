/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* --- Op 5: Stretch BLT / Scaling (Bidirectional: 2X Upscale & 0.5X Downscale) --- */
int gfx_run_sample_op5_stretch_blit(gfx_buf_t *buf_src)
{
    gfx_demo_printf("\r\n[Op 5] Stretch BLT (Bidirectional: 2X Upscale & 0.5X Downscale to LCD) ...\r\n");
    if (!buf_src)
    {
        return -1;
    }

    gfx_buf_t *buf_up = gfx_alloc(GFX_ALIGN64(128 * 128 * 4), 0);
    gfx_buf_t *buf_down = gfx_alloc(GFX_ALIGN64(32 * 32 * 4), 0);
    gfx_buf_t *buf_scale_arb = gfx_alloc(GFX_ALIGN64(48 * 48 * 4), 0);
    if (!buf_up || !buf_down || !buf_scale_arb)
    {
        if (buf_scale_arb)
        {
            gfx_free(buf_scale_arb);
        }
        if (buf_down)
        {
            gfx_free(buf_down);
        }
        if (buf_up)
        {
            gfx_free(buf_up);
        }
        return -1;
    }

    /* Case 5.1: 2X Upscaling (64x64 -> 128x128) */
    int ret_up = gfx_sample_stretch_blit(buf_src->buf_paddr, buf_up->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H, 128, 128,
                                         0, 0, 128, 128, GFX_ARGB8888);
    /* Render 2X Upscaling directly to LCD screen (64x64 -> 128x128 @ x:740, y:25) */
    int ret_lcd1 = gfx_sample_stretch_blit(buf_src->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH,
                                           LCD_HEIGHT, 740, 25, 128, 128, GFX_ARGB8888);

    /* Case 5.2: 0.5X Downscaling (64x64 -> 32x32) */
    int ret_down = gfx_sample_stretch_blit(buf_src->buf_paddr, buf_down->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H, 32,
                                           32, 0, 0, 32, 32, GFX_ARGB8888);
    /* Render 0.5X Downscaling directly to LCD screen (64x64 -> 32x32 @ x:885, y:25) */
    int ret_lcd2 = gfx_sample_stretch_blit(buf_src->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH,
                                           LCD_HEIGHT, 885, 25, 32, 32, GFX_ARGB8888);

    /* Case 5.3: 0.75X Arbitrary Scaling (64x64 -> 48x48 @ x:885, y:70) */
    int ret_arb = gfx_sample_stretch_blit(buf_src->buf_paddr, buf_scale_arb->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H,
                                          48, 48, 0, 0, 48, 48, GFX_ARGB8888);
    int ret_lcd3 = gfx_sample_stretch_blit(buf_src->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH,
                                           LCD_HEIGHT, 885, 70, 48, 48, GFX_ARGB8888);

    /* Render 1:1 Original Reference @ x:945, y:25 */
    int ret_lcd4 = gfx_sample_stretch_blit(buf_src->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH,
                                           LCD_HEIGHT, 945, 25, 64, 64, GFX_ARGB8888);

    gfx_cache_op(buf_up, GFX_GLOBAL_INVALIDATE);
    gfx_cache_op(buf_down, GFX_GLOBAL_INVALIDATE);
    gfx_cache_op(buf_scale_arb, GFX_GLOBAL_INVALIDATE);

    uint32_t crc_up = calculate_crc32((const uint8_t *)buf_up->buf_vaddr, 128 * 128 * 4);
    uint32_t crc_down = calculate_crc32((const uint8_t *)buf_down->buf_vaddr, 32 * 32 * 4);
    uint32_t crc_arb = calculate_crc32((const uint8_t *)buf_scale_arb->buf_vaddr, 48 * 48 * 4);

    int up_ok = (ret_up == 0) && (ret_lcd1 == 0) && (crc_up == GOLDEN_CRC_OP5_STRETCH_UP);
    int down_ok = (ret_down == 0) && (ret_lcd2 == 0) && (crc_down == GOLDEN_CRC_OP5_STRETCH_DOWN);
    int arb_ok = (ret_arb == 0) && (ret_lcd3 == 0) && (ret_lcd4 == 0) && (crc_arb == GOLDEN_CRC_OP5_STRETCH_ARB);

    gfx_demo_printf("  - [Case 5.1] 2X Upscaling   (64x64 -> 128x128): CRC32 = 0x%08X (Expected: 0x%08X) -> %s\r\n",
                    (unsigned int)crc_up, (unsigned int)GOLDEN_CRC_OP5_STRETCH_UP, up_ok ? "PASS" : "FAIL");
    gfx_demo_printf("  - [Case 5.2] 0.5X Downscale (64x64 -> 32x32)  : CRC32 = 0x%08X (Expected: 0x%08X) -> %s\r\n",
                    (unsigned int)crc_down, (unsigned int)GOLDEN_CRC_OP5_STRETCH_DOWN, down_ok ? "PASS" : "FAIL");
    gfx_demo_printf("  - [Case 5.3] 0.75X Scaling  (64x64 -> 48x48)  : CRC32 = 0x%08X (Expected: 0x%08X) -> %s\r\n",
                    (unsigned int)crc_arb, (unsigned int)GOLDEN_CRC_OP5_STRETCH_ARB, arb_ok ? "PASS" : "FAIL");

    gfx_free(buf_scale_arb);
    gfx_free(buf_down);
    gfx_free(buf_up);

    if (up_ok && down_ok && arb_ok)
    {
        gfx_demo_printf("[GFXTEST] case=op5_stretch_blit result=PASS detail=all_scaling_cases_verified\r\n");
        return 0;
    }

    gfx_demo_printf(
        "[GFXTEST] case=op5_stretch_blit result=FAIL detail=up_crc=0x%08X,down_crc=0x%08X,arb_crc=0x%08X\r\n",
        (unsigned int)crc_up, (unsigned int)crc_down, (unsigned int)crc_arb);
    return -1;
}
