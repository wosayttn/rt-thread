/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* --- Op 9: Hardware Dithering (RGBA8888 -> RGB565) & Display to LCD --- */
int gfx_run_sample_op9_dither(gfx_buf_t *buf_src)
{
    gfx_demo_printf("\r\n[Op 9] Hardware Dithering (Smooth Gradient RGBA8888 -> "
                    "RGB565) to LCD @ x:%d, y:%d ...\r\n",
                    POS_OP9_DITHER_X, POS_OP9_Y);
    (void)buf_src;

    gfx_buf_t *buf_grad_src = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
    gfx_buf_t *buf_dither_d = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 2), 0);
    gfx_buf_t *buf_nodither_d = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 2), 0);
    if (!buf_grad_src || !buf_dither_d || !buf_nodither_d)
    {
        if (buf_nodither_d)
        {
            gfx_free(buf_nodither_d);
        }
        if (buf_dither_d)
        {
            gfx_free(buf_dither_d);
        }
        if (buf_grad_src)
        {
            gfx_free(buf_grad_src);
        }
        return -1;
    }

    /* Generate smooth 256-level continuous color gradient (Deep Blue to Vivid
     * Cyan/Amber) */
    uint32_t *p_grad = (uint32_t *)buf_grad_src->buf_vaddr;
    for (int y = 0; y < SAMPLE_TILE_H; y++)
    {
        for (int x = 0; x < SAMPLE_TILE_W; x++)
        {
            uint8_t r = (uint8_t)((x * 255) / (SAMPLE_TILE_W - 1));
            uint8_t g = (uint8_t)((y * 255) / (SAMPLE_TILE_H - 1));
            uint8_t b = (uint8_t)(((x + y) * 255) / (SAMPLE_TILE_W + SAMPLE_TILE_H - 2));
            p_grad[y * SAMPLE_TILE_W + x] = (0xFFUL << 24) | (r << 16) | (g << 8) | b;
        }
    }
    gfx_cache_op(buf_grad_src, GFX_CACHE_CLEAN);

    gfx_sample_clear(buf_dither_d->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H, 0x0000,
                     GFX_RGB565);
    gfx_sample_clear(buf_nodither_d->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H,
                     0x0000, GFX_RGB565);

    /* 1. Hardware Dither: RGBA8888 -> RGB565 with GFX_DITHER enabled */
    int ret = gfx_sample_dither(buf_grad_src->buf_paddr, buf_dither_d->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H);

    /* 2. Standard conversion without dithering for comparison (visible banding) */
    int ret_nodither =
        gfx_sample_blit_format(buf_grad_src->buf_paddr, GFX_ARGB8888, SAMPLE_TILE_W, SAMPLE_TILE_H,
                               buf_nodither_d->buf_paddr, GFX_RGB565, SAMPLE_TILE_W, SAMPLE_TILE_H, 0, 0);

    /* 3. Render 3-Tile Comparison to LCD Panel:
     *    - Tile 1: 32bpp Source Gradient @ (510, 360)
     *    - Tile 2: 16bpp Non-Dithered (Truncation Banding) @ (590, 360)
     *    - Tile 3: 16bpp Hardware Dithered (Smooth Diffusion) @ (670, 360)
     */
    gfx_sample_direct_blit(buf_grad_src->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH, LCD_HEIGHT,
                           POS_OP9_SRC_X, POS_OP9_Y, GFX_ARGB8888);
    gfx_sample_blit_format(buf_nodither_d->buf_paddr, GFX_RGB565, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_FB_PADDR,
                           GFX_ARGB8888, LCD_WIDTH, LCD_HEIGHT, POS_OP9_NODITHER_X, POS_OP9_Y);
    gfx_sample_blit_format(buf_dither_d->buf_paddr, GFX_RGB565, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_FB_PADDR,
                           GFX_ARGB8888, LCD_WIDTH, LCD_HEIGHT, POS_OP9_DITHER_X, POS_OP9_Y);

    gfx_cache_op(buf_nodither_d, GFX_GLOBAL_INVALIDATE);
    gfx_cache_op(buf_dither_d, GFX_GLOBAL_INVALIDATE);

    uint32_t crc_src = calculate_crc32((const uint8_t *)buf_grad_src->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);
    uint32_t crc_nodither =
        calculate_crc32((const uint8_t *)buf_nodither_d->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 2);
    uint32_t crc_dither = calculate_crc32((const uint8_t *)buf_dither_d->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 2);

    int crc_match = (crc_src == GOLDEN_CRC_OP9_DITHER_SRC && crc_nodither == GOLDEN_CRC_OP9_DITHER_NODITHER &&
                     crc_dither == GOLDEN_CRC_OP9_DITHER_DITHERED);

    gfx_free(buf_nodither_d);
    gfx_free(buf_dither_d);
    gfx_free(buf_grad_src);

    if (ret == 0 && ret_nodither == 0 && crc_match)
    {
        gfx_demo_printf("  - Source       RGBA8888 (16KB) CRC32 = 0x%08X (MATCH): SUCCESS\r\n", (unsigned int)crc_src);
        gfx_demo_printf("  - Non-Dithered RGB565   (8KB)  CRC32 = 0x%08X (MATCH): SUCCESS\r\n",
                        (unsigned int)crc_nodither);
        gfx_demo_printf("  - Dithered     RGB565   (8KB)  CRC32 = 0x%08X (MATCH): SUCCESS\r\n",
                        (unsigned int)crc_dither);
        gfx_demo_printf("[GFXTEST] case=op9_dither result=PASS "
                        "detail=src_crc=0x%08X,nodither_crc=0x%08X,dither_crc=0x%08X\r\n",
                        (unsigned int)crc_src, (unsigned int)crc_nodither, (unsigned int)crc_dither);
        return 0;
    }

    gfx_demo_printf("  - Source       RGBA8888 (16KB) CRC32 = 0x%08X (Expected: 0x%08X)\r\n", (unsigned int)crc_src,
                    (unsigned int)GOLDEN_CRC_OP9_DITHER_SRC);
    gfx_demo_printf("  - Non-Dithered RGB565   (8KB)  CRC32 = 0x%08X (Expected: 0x%08X)\r\n",
                    (unsigned int)crc_nodither, (unsigned int)GOLDEN_CRC_OP9_DITHER_NODITHER);
    gfx_demo_printf("  - Dithered     RGB565   (8KB)  CRC32 = 0x%08X (Expected: 0x%08X)\r\n", (unsigned int)crc_dither,
                    (unsigned int)GOLDEN_CRC_OP9_DITHER_DITHERED);
    gfx_demo_printf("[GFXTEST] case=op9_dither result=FAIL "
                    "detail=src_crc=0x%08X,nodither_crc=0x%08X,dither_crc=0x%08X\r\n",
                    (unsigned int)crc_src, (unsigned int)crc_nodither, (unsigned int)crc_dither);
    return -1;
}
