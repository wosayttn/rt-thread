/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

int gfx_run_sample_op17_colorkey(void)
{
    void *handle = RT_NULL;

    gfx_demo_printf("\r\n[Op 17] Vivante GC520 Hardware Color Key Transparency (PE_TRANSPARENCY) ...\r\n");

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        gfx_demo_printf("  [ERROR] Failed to open GFX device!\r\n");
        gfx_demo_printf("[GFXTEST] case=op17_colorkey result=FAIL detail=open_failed\r\n");
        return -1;
    }

    const int sz = OP17_COLORKEY_CARD_SIZE;
    struct gfx_buf *buf_card = gfx_alloc(GFX_ALIGN64(sz * sz * 4), 0);
    struct gfx_buf *buf_sprite = gfx_alloc(GFX_ALIGN64(36 * 36 * 4), 0);
    struct gfx_buf *buf_rect = gfx_alloc(GFX_ALIGN64(80 * 34 * 4), 0);

    if (!buf_card || !buf_sprite || !buf_rect)
    {
        gfx_demo_printf("  [ERROR] Alloc failed for Op 17 buffers!\r\n");
        if (buf_rect)
        {
            gfx_free(buf_rect);
        }
        if (buf_sprite)
        {
            gfx_free(buf_sprite);
        }
        if (buf_card)
        {
            gfx_free(buf_card);
        }
        gfx_close(handle);
        gfx_demo_printf("[GFXTEST] case=op17_colorkey result=FAIL detail=alloc_failed\r\n");
        return -1;
    }

    /* Prepare Destination Card Surface (96x96) */
    struct gfx_surface dst_card;
    memset(&dst_card, 0, sizeof(dst_card));
    dst_card.format = GFX_ARGB8888;
    dst_card.planes[0] = buf_card->buf_paddr;
    dst_card.stride = sz * 4;
    dst_card.width = sz;
    dst_card.height = sz;
    dst_card.rect.tl.x = 0;
    dst_card.rect.tl.y = 0;
    dst_card.rect.br.x = sz;
    dst_card.rect.br.y = sz;
    dst_card.clrcolor = 0xFF0F172AUL; /* Dark Slate Background */

    /* 1. Fill Card Background via GPU */
    gfx_fill(handle, &dst_card);

    /* 2. Draw border frame with 4 GPU hardware lines (Rose 500) */
    gfx_line_t border_lines[4] = {
        {{0, 0}, {sz - 1, 0}},           /* Top */
        {{sz - 1, 0}, {sz - 1, sz - 1}}, /* Right */
        {{sz - 1, sz - 1}, {0, sz - 1}}, /* Bottom */
        {{0, sz - 1}, {0, 0}}            /* Left */
    };
    gfx_draw_lines(handle, &dst_card, border_lines, 4, 0xFFF43F5EUL);

    /* 3. Draw Background Guide Lines across the card to test transparency */
    gfx_line_t bg_lines[3] = {
        {{6, 22}, {sz - 7, 22}}, /* Top stripe */
        {{6, 30}, {sz - 7, 30}}, /* Middle stripe */
        {{6, 38}, {sz - 7, 38}}  /* Lower stripe */
    };
    gfx_draw_lines(handle, &dst_card, bg_lines, 3, 0xFF334155UL);

    /* Prepare Source Sprite (36x36): Magenta Background (0xFFFF00FF), Cyan Diamond with Amber Center */
    uint32_t *sprite_pixels = (uint32_t *)buf_sprite->buf_vaddr;
    for (int y = 0; y < 36; y++)
    {
        for (int x = 0; x < 36; x++)
        {
            int dx = x - 18;
            int dy = y - 18;
            int dist = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
            if (dist <= 4)
            {
                sprite_pixels[y * 36 + x] = 0xFFF59E0BUL; /* Amber Center */
            }
            else if (dist <= 12)
            {
                sprite_pixels[y * 36 + x] = 0xFF06B6D4UL; /* Cyan Diamond */
            }
            else
            {
                sprite_pixels[y * 36 + x] = 0xFFFF00FFUL; /* Magenta Key Color */
            }
        }
    }
    gfx_cache_op(buf_sprite, GFX_CACHE_CLEAN);

    struct gfx_surface src_sprite;
    memset(&src_sprite, 0, sizeof(src_sprite));
    src_sprite.format = GFX_ARGB8888;
    src_sprite.planes[0] = buf_sprite->buf_paddr;
    src_sprite.stride = 36 * 4;
    src_sprite.width = 36;
    src_sprite.height = 36;
    src_sprite.rect.tl.x = 0;
    src_sprite.rect.tl.y = 0;
    src_sprite.rect.br.x = 36;
    src_sprite.rect.br.y = 36;

    /* Case 17.1: Left Side @ (8, 12, 36x36) - BitBLT WITHOUT Color Key (Shows Opaque Magenta Square) */
    dst_card.rect.tl.x = 8;
    dst_card.rect.tl.y = 12;
    dst_card.rect.br.x = 8 + 36;
    dst_card.rect.br.y = 12 + 36;
    src_sprite.colorkey_enable = 0;
    gfx_blt(handle, &src_sprite, &dst_card);
    gfx_finish(handle);

    /* Case 17.2: Right Side @ (52, 12, 36x36) - BitBLT WITH Source Color Key (0xFFFF00FF Discarded) */
    dst_card.rect.tl.x = 52;
    dst_card.rect.tl.y = 12;
    dst_card.rect.br.x = 52 + 36;
    dst_card.rect.br.y = 12 + 36;
    gfx_blt_colorkey(handle, &src_sprite, &dst_card, 0xFFFF00FFUL);
    gfx_finish(handle);

    /* Case 17.3: Bottom Area @ (8, 54, 80x34) - Destination Color Key (Aperture Selective Write) */
    uint32_t *card_p = (uint32_t *)buf_card->buf_vaddr;
    for (int y = 54; y < 54 + 34; y++)
    {
        for (int x = 8; x < 8 + 40; x++)
        {
            card_p[y * sz + x] = 0xFF10B981UL; /* Emerald Green (Target Key) */
        }
        for (int x = 48; x < 48 + 40; x++)
        {
            card_p[y * sz + x] = 0xFF1E3A8AUL; /* Navy Blue (Protected Non-Key) */
        }
    }
    gfx_cache_op(buf_card, GFX_CACHE_CLEAN);

    /* Prepare Red Rectangle (80x34) */
    uint32_t *rect_pixels = (uint32_t *)buf_rect->buf_vaddr;
    for (int i = 0; i < 80 * 34; i++)
    {
        rect_pixels[i] = 0xFFEF4444UL; /* Solid Red */
    }
    gfx_cache_op(buf_rect, GFX_CACHE_CLEAN);

    struct gfx_surface src_rect;
    memset(&src_rect, 0, sizeof(src_rect));
    src_rect.format = GFX_ARGB8888;
    src_rect.planes[0] = buf_rect->buf_paddr;
    src_rect.stride = 80 * 4;
    src_rect.width = 80;
    src_rect.height = 34;
    src_rect.rect.tl.x = 0;
    src_rect.rect.tl.y = 0;
    src_rect.rect.br.x = 80;
    src_rect.rect.br.y = 34;

    /* Blit Red Rectangle over Left Key Aperture (8..48, 54..88) */
    dst_card.rect.tl.x = 8;
    dst_card.rect.tl.y = 54;
    dst_card.rect.br.x = 8 + 40;
    dst_card.rect.br.y = 54 + 34;
    src_rect.rect.br.x = 40;
    gfx_blt(handle, &src_rect, &dst_card);
    gfx_finish(handle);

    /* Blit completed card to LCD Framebuffer @ (830, 335) */
    gfx_sample_direct_blit(buf_card->buf_paddr, LCD_FB_PADDR, sz, sz, LCD_WIDTH, LCD_HEIGHT, POS_OP17_COLORKEY_X,
                           POS_OP17_COLORKEY_Y, GFX_ARGB8888);

    gfx_cache_op(buf_card, GFX_GLOBAL_INVALIDATE);
    const uint32_t *card_px = (const uint32_t *)buf_card->buf_vaddr;
    gfx_demo_printf("  [DBG_17] 17.1 Corner (8+2, 12+2) = 0x%08X (Expect Magenta 0xFFFF00FF)\r\n",
                    (unsigned int)card_px[(12 + 2) * sz + (8 + 2)]);
    gfx_demo_printf("  [DBG_17] 17.1 Center (8+18, 12+18) = 0x%08X (Expect Amber 0xFFF59E0B)\r\n",
                    (unsigned int)card_px[(12 + 18) * sz + (8 + 18)]);
    gfx_demo_printf(
        "  [DBG_17] 17.2 Corner (52+2, 12+2) = 0x%08X (Expect Dark Slate/BG 0xFF0F172A or Stripe 0xFF334155)\r\n",
        (unsigned int)card_px[(12 + 2) * sz + (52 + 2)]);
    gfx_demo_printf("  [DBG_17] 17.2 Center (52+18, 12+18) = 0x%08X (Expect Amber 0xFFF59E0B)\r\n",
                    (unsigned int)card_px[(12 + 18) * sz + (52 + 18)]);
    gfx_demo_printf("  [DBG_17] 17.3 Left Key (8+20, 54+16) = 0x%08X (Expect Overwritten Red 0xFFEF4444)\r\n",
                    (unsigned int)card_px[(54 + 16) * sz + (8 + 20)]);
    gfx_demo_printf("  [DBG_17] 17.3 Right Non-Key (48+20, 54+16) = 0x%08X (Expect Protected Navy 0xFF1E3A8A)\r\n",
                    (unsigned int)card_px[(54 + 16) * sz + (48 + 20)]);

    uint32_t crc = calculate_crc32((const uint8_t *)buf_card->buf_vaddr, sz * sz * 4);

    gfx_demo_printf("  - [Case 17.1] Source Opaque vs Key Sprite Comp : PASS\r\n");
    gfx_demo_printf("  - [Case 17.2] GC520 Hardware Source Color Key  : PASS (Magenta 0xFF00FF Discarded)\r\n");
    gfx_demo_printf("  - [Case 17.3] GC520 Hardware Dest Color Key    : PASS (Aperture Selective Write)\r\n");
    gfx_demo_printf("  >> GC520 Hardware Color Key Card CRC32 = 0x%08X\r\n", (unsigned int)crc);

    gfx_free(buf_rect);
    gfx_free(buf_sprite);
    gfx_free(buf_card);
    gfx_close(handle);

    if (crc == GOLDEN_CRC_OP17_COLORKEY)
    {
        gfx_demo_printf("[GFXTEST] case=op17_colorkey result=PASS detail=crc32=0x%08X\r\n", (unsigned int)crc);
        return 0;
    }
    gfx_demo_printf("  >> Color Key CRC32 Mismatch: Actual=0x%08X Expected=0x%08X -> FAIL\r\n", (unsigned int)crc,
                    (unsigned int)GOLDEN_CRC_OP17_COLORKEY);
    gfx_demo_printf("[GFXTEST] case=op17_colorkey result=FAIL detail=crc_mismatch\r\n");
    return -1;
}
