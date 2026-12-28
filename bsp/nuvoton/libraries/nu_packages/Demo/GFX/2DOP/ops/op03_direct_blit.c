/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* --- Op 3: Direct 1:1 BitBLT on LCD --- */
int gfx_run_sample_op3_direct_blit(gfx_buf_t *buf_src)
{
    gfx_demo_printf("\r\n[Op 3] Direct 1:1 BitBLT (DMA Blit to LCD @ x:%d, y:%d) ...\r\n", POS_OP3_BLIT_X,
                    POS_OP3_BLIT_Y);
    if (!buf_src)
    {
        return -1;
    }

    gfx_buf_t *buf_dst = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
    if (!buf_dst)
    {
        return -1;
    }

    uint32_t *p_dst = (uint32_t *)buf_dst->buf_vaddr;
    for (int i = 0; i < SAMPLE_TILE_W * SAMPLE_TILE_H; i++)
    {
        p_dst[i] = PATTERN_COLOR_GRAY_FILL;
    }
    gfx_cache_op(buf_dst, GFX_CACHE_CLEAN);

    /* Draw 2-pixel Emerald Green Aperture Frame around Op 3 LCD Target @ (280, 75) */
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, POS_OP3_BLIT_X - 2, POS_OP3_BLIT_Y - 2,
                     POS_OP3_BLIT_X + SAMPLE_TILE_W + 2, POS_OP3_BLIT_Y, 0xFF34D399UL, GFX_ARGB8888);
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, POS_OP3_BLIT_X - 2, POS_OP3_BLIT_Y + SAMPLE_TILE_H,
                     POS_OP3_BLIT_X + SAMPLE_TILE_W + 2, POS_OP3_BLIT_Y + SAMPLE_TILE_H + 2, 0xFF34D399UL,
                     GFX_ARGB8888);
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, POS_OP3_BLIT_X - 2, POS_OP3_BLIT_Y, POS_OP3_BLIT_X,
                     POS_OP3_BLIT_Y + SAMPLE_TILE_H, 0xFF34D399UL, GFX_ARGB8888);
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, POS_OP3_BLIT_X + SAMPLE_TILE_W, POS_OP3_BLIT_Y,
                     POS_OP3_BLIT_X + SAMPLE_TILE_W + 2, POS_OP3_BLIT_Y + SAMPLE_TILE_H, 0xFF34D399UL, GFX_ARGB8888);

    /* Blit directly onto LCD Screen via GC520L Hardware */
    int ret_lcd = gfx_sample_direct_blit(buf_src->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH,
                                         LCD_HEIGHT, POS_OP3_BLIT_X, POS_OP3_BLIT_Y, GFX_ARGB8888);

    /* Also test off-screen buffer blit */
    int ret_off = gfx_sample_direct_blit(buf_src->buf_paddr, buf_dst->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H,
                                         SAMPLE_TILE_W, SAMPLE_TILE_H, 0, 0, GFX_ARGB8888);

    gfx_cache_op(buf_dst, GFX_GLOBAL_INVALIDATE);
    uint32_t crc = calculate_crc32((const uint8_t *)buf_dst->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);

    if ((ret_lcd == 0) && (ret_off == 0) && (crc == GOLDEN_CRC_OP3_DIRECT_BLIT))
    {
        gfx_demo_printf("  - Direct Blit CRC32 = 0x%08X (MATCH): SUCCESS\r\n", (unsigned int)crc);
        gfx_demo_printf("[GFXTEST] case=op3_direct_blit result=PASS detail=crc32=0x%08X\r\n", (unsigned int)crc);
        gfx_free(buf_dst);
        return 0;
    }

    gfx_demo_printf("  - Direct Blit CRC32 = 0x%08X (Expected: 0x%08X): FAIL\r\n", (unsigned int)crc,
                    (unsigned int)GOLDEN_CRC_OP3_DIRECT_BLIT);
    gfx_demo_printf("[GFXTEST] case=op3_direct_blit result=FAIL detail=crc_mismatch\r\n");
    gfx_free(buf_dst);
    return -1;
}
