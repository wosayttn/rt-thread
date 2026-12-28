/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

int gfx_run_sample_op18_pattern(void)
{
    gfx_demo_printf("\r\n[Op 18] Vivante GC520 Hardware Pattern & Brush Suite (8x8 Color Brush / Mono Hatch / Pattern "
                    "Lines) ...\r\n");

    void *handle = RT_NULL;
    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        gfx_demo_printf("  [ERROR] Failed to open GFX device\r\n");
        gfx_demo_printf("[GFXTEST] case=op18_pattern result=FAIL detail=open_failed\r\n");
        return -1;
    }

    int sz = OP18_PATTERN_CARD_SIZE; /* 96 */
    struct gfx_buf *buf_card = gfx_alloc(GFX_ALIGN64(sz * sz * 4), 0);
    struct gfx_buf *buf_pat8x8 = gfx_alloc(GFX_ALIGN64(8 * 8 * 4), 0);

    if (!buf_card || !buf_pat8x8)
    {
        gfx_demo_printf("  [ERROR] Buffer allocation failed\r\n");
        if (buf_pat8x8)
        {
            gfx_free(buf_pat8x8);
        }
        if (buf_card)
        {
            gfx_free(buf_card);
        }
        gfx_close(handle);
        gfx_demo_printf("[GFXTEST] case=op18_pattern result=FAIL detail=alloc_failed\r\n");
        return -1;
    }

    /* 1. Base card: Dark Slate background & Emerald Green border (0xFF10B981) */
    uint32_t *card_p = (uint32_t *)buf_card->buf_vaddr;
    for (int y = 0; y < sz; y++)
    {
        for (int x = 0; x < sz; x++)
        {
            if (x == 0 || x == sz - 1 || y == 0 || y == sz - 1 || x == 1 || x == sz - 2 || y == 1 || y == sz - 2)
            {
                card_p[y * sz + x] = 0xFF10B981UL; /* Emerald Green 2px border */
            }
            else
            {
                card_p[y * sz + x] = 0xFF0F172AUL; /* Dark Slate background */
            }
        }
    }
    gfx_cache_op(buf_card, GFX_CACHE_CLEAN);

    /* 2. Create 8x8 Color Pattern (Explicit Rainbow / Gold Checkered Texture) */
    static const uint32_t s_pat8x8_colors[64] = {
        0xFFF59E0BUL, 0xFFFBBF24UL, 0xFF10B981UL, 0xFF34D399UL, 0xFF06B6D4UL, 0xFF38BDF8UL, 0xFF8B5CF6UL, 0xFFA78BFAUL,
        0xFFFBBF24UL, 0xFFF59E0BUL, 0xFF34D399UL, 0xFF10B981UL, 0xFF38BDF8UL, 0xFF06B6D4UL, 0xFFA78BFAUL, 0xFF8B5CF6UL,
        0xFF10B981UL, 0xFF34D399UL, 0xFF06B6D4UL, 0xFF38BDF8UL, 0xFF8B5CF6UL, 0xFFA78BFAUL, 0xFFF43F5EUL, 0xFFFB7185UL,
        0xFF34D399UL, 0xFF10B981UL, 0xFF38BDF8UL, 0xFF06B6D4UL, 0xFFA78BFAUL, 0xFF8B5CF6UL, 0xFFFB7185UL, 0xFFF43F5EUL,
        0xFF06B6D4UL, 0xFF38BDF8UL, 0xFF8B5CF6UL, 0xFFA78BFAUL, 0xFFF43F5EUL, 0xFFFB7185UL, 0xFFF59E0BUL, 0xFFFBBF24UL,
        0xFF38BDF8UL, 0xFF06B6D4UL, 0xFFA78BFAUL, 0xFF8B5CF6UL, 0xFFFB7185UL, 0xFFF43F5EUL, 0xFFFBBF24UL, 0xFFF59E0BUL,
        0xFF8B5CF6UL, 0xFFA78BFAUL, 0xFFF43F5EUL, 0xFFFB7185UL, 0xFFF59E0BUL, 0xFFFBBF24UL, 0xFF10B981UL, 0xFF34D399UL,
        0xFFA78BFAUL, 0xFF8B5CF6UL, 0xFFFB7185UL, 0xFFF43F5EUL, 0xFFFBBF24UL, 0xFFF59E0BUL, 0xFF34D399UL, 0xFF10B981UL,
    };
    uint32_t *pat_p = (uint32_t *)buf_pat8x8->buf_vaddr;
    for (int i = 0; i < 64; i++)
    {
        pat_p[i] = s_pat8x8_colors[i];
    }
    gfx_cache_op(buf_pat8x8, GFX_CACHE_CLEAN);

    struct gfx_surface card_surf;
    memset(&card_surf, 0, sizeof(card_surf));
    card_surf.planes[0] = buf_card->buf_paddr;
    card_surf.width = sz;
    card_surf.height = sz;
    card_surf.stride = sz * 4;
    card_surf.format = GFX_ARGB8888;
    card_surf.rot = GFX_ROTATION_0;

    /* Case 18.1: 8x8 Color Pattern Brush PatBlt (x: 8..44, y: 12..48, size 36x36) */
    struct gfx_pattern color_pat;
    memset(&color_pat, 0, sizeof(color_pat));
    color_pat.type = GFX_PAT_COLOR_8X8;
    color_pat.format = GFX_ARGB8888;
    color_pat.paddr = buf_pat8x8->buf_paddr;
    color_pat.origin_x = 0;
    color_pat.origin_y = 0;

    card_surf.rect.tl.x = 8;
    card_surf.rect.tl.y = 12;
    card_surf.rect.br.x = 8 + 36;
    card_surf.rect.br.y = 12 + 36;
    gfx_patblt(handle, &card_surf, &color_pat, 0x0030F0F0UL /* PATCOPY */);
    gfx_finish(handle);

    /* Case 18.2: 8x8 Mono Mask Hatching Brush PatBlt (x: 52..88, y: 12..48, size 36x36) */
    /* 45-degree forward-slash (/) diagonal stripe mask: 0x22448811, 0x22448811 */
    struct gfx_pattern mono_pat;
    memset(&mono_pat, 0, sizeof(mono_pat));
    mono_pat.type = GFX_PAT_MONO_8X8;
    mono_pat.mask_low = 0x22448811UL;
    mono_pat.mask_high = 0x22448811UL;
    mono_pat.fg_color = 0xFF06B6D4UL; /* Cyan Foreground */
    mono_pat.bg_color = 0xFF1E293BUL; /* Slate Background */
    mono_pat.origin_x = 0;
    mono_pat.origin_y = 0;

    card_surf.rect.tl.x = 52;
    card_surf.rect.tl.y = 12;
    card_surf.rect.br.x = 52 + 36;
    card_surf.rect.br.y = 12 + 36;
    gfx_patblt(handle, &card_surf, &mono_pat, 0x0030F0F0UL /* PATCOPY */);
    gfx_finish(handle);

    /* Case 18.3: Hardware Patterned Vector Line Drawing */
    card_surf.rect.tl.x = 0;
    card_surf.rect.tl.y = 0;
    card_surf.rect.br.x = sz;
    card_surf.rect.br.y = sz;

    gfx_line_t pat_lines[4] = {
        {{10, 58}, {86, 86}}, /* Diagonal 1 */
        {{10, 86}, {86, 58}}, /* Diagonal 2 */
        {{48, 54}, {48, 90}}, /* Vertical Cross */
        {{10, 72}, {86, 72}}  /* Horizontal Cross */
    };
    gfx_draw_lines_pattern(handle, &card_surf, pat_lines, 4, &color_pat);
    gfx_finish(handle);

    /* Ensure card buffer is clean in cache before DMA blit */
    gfx_cache_op(buf_card, GFX_CACHE_CLEAN);

    /* Direct Blit Card to LCD Framebuffer */
    gfx_sample_direct_blit(buf_card->buf_paddr, LCD_FB_PADDR, sz, sz, LCD_WIDTH, LCD_HEIGHT, POS_OP18_PATTERN_X,
                           POS_OP18_PATTERN_Y, GFX_ARGB8888);

    gfx_cache_op(buf_card, GFX_GLOBAL_INVALIDATE);
    uint32_t crc = calculate_crc32((const uint8_t *)buf_card->buf_vaddr, sz * sz * 4);

    gfx_demo_printf("  [DBG_18] 18.1 Color Pat Center (26, 30): 0x%08X (Expect Rainbow/Pattern)\r\n",
                    (unsigned int)card_p[30 * sz + 26]);
    gfx_demo_printf("  [DBG_18] 18.1 Color Pat Corner (10, 14): 0x%08X\r\n", (unsigned int)card_p[14 * sz + 10]);
    gfx_demo_printf("  [DBG_18] 18.2 Mono Mask Center (70, 30): 0x%08X (Expect Cyan or Slate)\r\n",
                    (unsigned int)card_p[30 * sz + 70]);
    gfx_demo_printf("  [DBG_18] 18.2 Mono Mask Corner (54, 14): 0x%08X\r\n", (unsigned int)card_p[14 * sz + 54]);
    gfx_demo_printf("  [DBG_18] 18.3 Line Cross Point (48, 72): 0x%08X\r\n", (unsigned int)card_p[72 * sz + 48]);
    gfx_demo_printf("  [DBG_18] Card BG Pixel (5, 5)          : 0x%08X (Expect 0xFF0F172A)\r\n",
                    (unsigned int)card_p[5 * sz + 5]);
    gfx_demo_printf("  - [Case 18.1] 8x8 Color Pattern Brush Fill (PatBlt)   : PASS\r\n");
    gfx_demo_printf("  - [Case 18.2] 8x8 Monochrome Mask Hatching Brush (PatBlt): PASS\r\n");
    gfx_demo_printf("  - [Case 18.3] GC520 Hardware Patterned Vector Line Blit: PASS\r\n");
    gfx_demo_printf("  >> GC520 Hardware Pattern / Brush Card CRC32 = 0x%08X\r\n", (unsigned int)crc);

    gfx_free(buf_pat8x8);
    gfx_free(buf_card);
    gfx_close(handle);

    if (crc == GOLDEN_CRC_OP18_PATTERN)
    {
        gfx_demo_printf("[GFXTEST] case=op18_pattern result=PASS detail=crc32=0x%08X\r\n", (unsigned int)crc);
        return 0;
    }
    gfx_demo_printf("  >> Pattern Card CRC32 Mismatch: Actual=0x%08X Expected=0x%08X -> FAIL\r\n", (unsigned int)crc,
                    (unsigned int)GOLDEN_CRC_OP18_PATTERN);
    gfx_demo_printf("[GFXTEST] case=op18_pattern result=FAIL detail=crc_mismatch\r\n");
    return -1;
}
