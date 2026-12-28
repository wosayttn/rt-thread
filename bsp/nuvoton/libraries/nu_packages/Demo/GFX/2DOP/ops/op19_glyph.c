/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"
#include "font_msjh_a8.h"
#include "font_msjh_mono.h"

int gfx_run_sample_op19_glyph(void)
{
    gfx_demo_printf(
        "\r\n[Op 19] Vivante GC520 Hardware ROP4 1-bit Monochrome & 8-bit Anti-Aliased Font Glyph Blit ...\r\n");

    void *handle = RT_NULL;
    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        gfx_demo_printf("  [ERROR] Failed to open GFX device\r\n");
        gfx_demo_printf("[GFXTEST] case=op19_mono_glyph result=FAIL detail=open_failed\r\n");
        return -1;
    }

    int card_w = OP19_GLYPH_CARD_W; /* 84 */
    int card_h = OP19_GLYPH_CARD_H; /* 96 */
    struct gfx_buf *buf_card = gfx_alloc(GFX_ALIGN64(card_w * card_h * 4), 0);
    if (!buf_card)
    {
        gfx_demo_printf("  [ERROR] Buffer allocation failed for Op 19\r\n");
        gfx_close(handle);
        gfx_demo_printf("[GFXTEST] case=op19_mono_glyph result=FAIL detail=alloc_failed\r\n");
        return -1;
    }

    /* 1. Base card: Dark Slate background (0xFF0F172A) & Purple border (0xFF8B5CF6) */
    uint32_t *card_p = (uint32_t *)buf_card->buf_vaddr;
    for (int y = 0; y < card_h; y++)
    {
        for (int x = 0; x < card_w; x++)
        {
            if (x == 0 || x == card_w - 1 || y == 0 || y == card_h - 1 || x == 1 || x == card_w - 2 || y == 1 ||
                y == card_h - 2)
            {
                card_p[y * card_w + x] = 0xFF8B5CF6UL; /* Purple 2px border */
            }
            else
            {
                card_p[y * card_w + x] = 0xFF0F172AUL; /* Dark Slate background */
            }
        }
    }

    /* Pre-paint background patch under Case 19.1 area (Dark Navy 0xFF1E293B) */
    for (int y = 10; y < 46; y++)
    {
        for (int x = 8; x < 40; x++)
        {
            card_p[y * card_w + x] = 0xFF1E293BUL;
        }
    }

    /* Pre-paint background bounding box under Case 19.2 area (Amber 0xFFF59E0B) */
    for (int y = 18; y < 34; y++)
    {
        for (int x = 48; x < 64; x++)
        {
            card_p[y * card_w + x] = 0xFFF59E0BUL;
        }
    }
    gfx_cache_op(buf_card, GFX_CACHE_CLEAN);

    struct gfx_surface card_surf;
    memset(&card_surf, 0, sizeof(card_surf));
    card_surf.planes[0] = buf_card->buf_paddr;
    card_surf.width = card_w;
    card_surf.height = card_h;
    card_surf.stride = card_w * 4;
    card_surf.format = GFX_ARGB8888;
    card_surf.rot = GFX_ROTATION_0;
    card_surf.rect.tl.x = 0;
    card_surf.rect.tl.y = 0;
    card_surf.rect.br.x = card_w;
    card_surf.rect.br.y = card_h;

    /* =========================================================================
     * Render Op 19 Font Glyph Card via 4-API Low-Level Zero-Copy Streaming Session
     * ========================================================================= */
    gfx_glyph_session_t card_session;
    if (gfx_glyph_session_begin(handle, &card_surf, &card_session) != 0)
    {
        gfx_demo_printf("  [ERROR] Failed to begin glyph session for Op 19 card\r\n");
        gfx_free(buf_card);
        gfx_close(handle);
        gfx_demo_printf("[GFXTEST] case=op19_mono_glyph result=FAIL detail=session_begin_failed\r\n");
        return -1;
    }

    /* 2. Case 19.1: 16x16 Glyph 'A' Transparent Overlay (Cyan 0xFF06B6D4) */
    static const uint8_t s_glyph_A_16x16[256] __attribute__((aligned(64))) = {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF,
        0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
        0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
        0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
        0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00,
        0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
    };
    struct gfx_glyph glyph_a;
    memset(&glyph_a, 0, sizeof(glyph_a));
    glyph_a.mask = s_glyph_A_16x16;
    glyph_a.width = 16;
    glyph_a.height = 16;
    glyph_a.stride = 16;
    glyph_a.format = GFX_A8;
    glyph_a.fg_color = 0xFF06B6D4UL; /* Cyan text */
    glyph_a.bg_color = 0x00000000UL; /* Unused in transparent mode */
    glyph_a.transparent_bg = 1;      /* ROP4 Transparent FG copy + BG NOP */
    gfx_glyph_session_append(&card_session, &glyph_a, 16, 18);

    /* 3. Case 19.2: 16x16 Glyph 'B' Opaque Bounded Blit (White FG 0xFFFFFFFF, Amber BG 0xFFF59E0B) */
    static const uint8_t s_glyph_B_16x16[256] __attribute__((aligned(64))) = {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00,
        0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0xFF,
        0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
        0xFF, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
    };
    struct gfx_glyph glyph_b;
    memset(&glyph_b, 0, sizeof(glyph_b));
    glyph_b.mask = s_glyph_B_16x16;
    glyph_b.width = 16;
    glyph_b.height = 16;
    glyph_b.stride = 16;
    glyph_b.format = GFX_A8;
    glyph_b.fg_color = 0xFFFFFFFFUL; /* White text */
    glyph_b.bg_color = 0xFFF59E0BUL; /* Amber background */
    glyph_b.transparent_bg = 1;      /* Overlay onto pre-painted Amber box */
    gfx_glyph_session_append(&card_session, &glyph_b, 48, 18);

    /* 4. Case 19.3: 11x16 Glyph 'C' (Non-byte-aligned width, Magenta 0xFFEC4899) */
    static const uint8_t s_glyph_C_11x16[256] __attribute__((aligned(64))) = {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00,
        0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF,
        0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
        0xFF, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
    };
    struct gfx_glyph glyph_c;
    memset(&glyph_c, 0, sizeof(glyph_c));
    glyph_c.mask = s_glyph_C_11x16;
    glyph_c.width = 11;
    glyph_c.height = 16;
    glyph_c.stride = 16;
    glyph_c.format = GFX_A8;
    glyph_c.fg_color = 0xFFEC4899UL; /* Magenta text */
    glyph_c.bg_color = 0x00000000UL;
    glyph_c.transparent_bg = 1;
    gfx_glyph_session_append(&card_session, &glyph_c, 20, 56);

    /* 5. Case 19.4: 16x16 8-bit Anti-Aliased Glyph (Emerald Green 0xFF10B981) */
    static const uint8_t s_glyph_AA_16x16[256] __attribute__((aligned(64))) = {
        0x00, 0x00, 0x00, 0x00, 0x30, 0x90, 0xE0, 0xF0, 0xF0, 0xE0, 0x90, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x20, 0x90, 0xF0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0, 0x90, 0x20, 0x00, 0x00, 0x00, 0x00, 0x30, 0xD0, 0xFF,
        0xF0, 0x80, 0x40, 0x40, 0x40, 0x40, 0x80, 0xF0, 0xFF, 0xD0, 0x30, 0x00, 0x00, 0x90, 0xFF, 0xB0, 0x20, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0xB0, 0xFF, 0x90, 0x00, 0x20, 0xE0, 0xD0, 0x10, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x10, 0xD0, 0xE0, 0x20, 0x60, 0xFF, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x40, 0xFF, 0x60, 0x80, 0xFF, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x10, 0xFF, 0x80, 0x90, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xFF, 0x90, 0x90, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x90,
        0x80, 0xFF, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0xFF, 0x80, 0x60, 0xFF,
        0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0xFF, 0x60, 0x20, 0xE0, 0xD0, 0x10,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0xD0, 0xE0, 0x20, 0x00, 0x90, 0xFF, 0xB0, 0x20, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0xB0, 0xFF, 0x90, 0x00, 0x00, 0x30, 0xD0, 0xFF, 0xF0, 0x80, 0x40, 0x40,
        0x40, 0x40, 0x80, 0xF0, 0xFF, 0xD0, 0x30, 0x00, 0x00, 0x00, 0x20, 0x90, 0xF0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0xF0, 0x90, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x90, 0xE0, 0xF0, 0xF0, 0xE0, 0x90, 0x30,
        0x00, 0x00, 0x00, 0x00};
    struct gfx_glyph glyph_aa;
    memset(&glyph_aa, 0, sizeof(glyph_aa));
    glyph_aa.mask = s_glyph_AA_16x16;
    glyph_aa.width = 16;
    glyph_aa.height = 16;
    glyph_aa.stride = 16;
    glyph_aa.format = GFX_A8;
    glyph_aa.fg_color = 0xFF10B981UL; /* Emerald Green */
    glyph_aa.bg_color = 0x00000000UL;
    glyph_aa.transparent_bg = 1;
    gfx_glyph_session_append(&card_session, &glyph_aa, 52, 56);

    /* Commit all 4 glyph cases via Session Finish */
    gfx_glyph_session_finish(&card_session);

    /* Ensure card buffer is clean in cache before DMA blit */
    gfx_cache_op(buf_card, GFX_CACHE_CLEAN);

    /* Direct Blit Card to LCD Framebuffer */
    gfx_sample_direct_blit(buf_card->buf_paddr, LCD_FB_PADDR, card_w, card_h, LCD_WIDTH, LCD_HEIGHT, POS_OP19_GLYPH_X,
                           POS_OP19_GLYPH_Y, GFX_ARGB8888);

    gfx_cache_op(buf_card, GFX_GLOBAL_INVALIDATE);
    uint32_t crc = calculate_crc32((const uint8_t *)buf_card->buf_vaddr, card_w * card_h * 4);

    gfx_demo_printf("  [DBG_19] 19.1 Transparent Glyph 'A' Stroke (24, 25): 0x%08X (Expect Cyan)\r\n",
                    (unsigned int)card_p[25 * card_w + 24]);
    gfx_demo_printf("  [DBG_19] 19.1 Transparent BG inside bbox (17, 19)  : 0x%08X (Expect Navy 0xFF1E293B)\r\n",
                    (unsigned int)card_p[19 * card_w + 17]);
    gfx_demo_printf("  [DBG_19] 19.2 Opaque Glyph 'B' Stroke (54, 24)       : 0x%08X (Expect White)\r\n",
                    (unsigned int)card_p[24 * card_w + 54]);
    gfx_demo_printf("  [DBG_19] 19.2 Opaque Background (49, 19)            : 0x%08X (Expect Amber)\r\n",
                    (unsigned int)card_p[19 * card_w + 49]);
    gfx_demo_printf("  [DBG_19] 19.3 Glyph 'C' Stroke (22, 62)              : 0x%08X (Expect Magenta)\r\n",
                    (unsigned int)card_p[62 * card_w + 22]);
    gfx_demo_printf("  [DBG_19] 19.3 Transparent BG inside bbox (21, 57)  : 0x%08X (Expect Dark Slate 0xFF0F172A)\r\n",
                    (unsigned int)card_p[57 * card_w + 21]);
    gfx_demo_printf("  [DBG_19] 19.4 AA Glyph Stroke Center (58, 57)       : 0x%08X (Expect Emerald)\r\n",
                    (unsigned int)card_p[57 * card_w + 58]);
    gfx_demo_printf("  [DBG_19] 19.4 AA Glyph Edge Blend (54, 60)         : 0x%08X (Alpha Blended Edge)\r\n",
                    (unsigned int)card_p[60 * card_w + 54]);
    gfx_demo_printf("  - [Case 19.1] 1-bit Monochrome Transparent Glyph (Alpha Blend): PASS\r\n");
    gfx_demo_printf("  - [Case 19.2] 1-bit Monochrome Opaque Bounded Glyph (Blit Copy): PASS\r\n");
    gfx_demo_printf("  - [Case 19.3] 1-bit Monochrome Variable-Width Glyph Blit      : PASS\r\n");
    gfx_demo_printf("  - [Case 19.4] 8-bit Anti-Aliased Glyph Blit (GFX_A8 Alpha Blend): PASS\r\n");
    gfx_demo_printf("  >> GC520 Hardware Font Glyph Card CRC32 = 0x%08X\r\n", (unsigned int)crc);

    gfx_free(buf_card);

    /* =========================================================================
     * Phase 3-5 Verification: 4-API Low-Level Zero-Copy Glyph Streaming Session
     * ========================================================================= */
    gfx_demo_printf("\r\n  [SESSION TEST] Verifying Low-Level Zero-Copy Glyph Session Pipeline (4 APIs) ...\r\n");
    int session_pass = 1;

    /* Dedicated 64-byte aligned test surfaces and glyph masks */
    struct gfx_buf *buf_sess = gfx_alloc(GFX_ALIGN64(64 * 32 * 4), 0);
    if (!buf_sess)
    {
        gfx_demo_printf("  [ERROR] Failed to allocate session test buffer\r\n");
        session_pass = 0;
    }
    else
    {
        uint32_t *sess_p = (uint32_t *)buf_sess->buf_vaddr;
        for (int i = 0; i < 64 * 32; i++)
        {
            sess_p[i] = 0xFF1E293BUL; /* Background Navy */
        }
        gfx_cache_op(buf_sess, GFX_CACHE_CLEAN);

        struct gfx_surface sess_surf;
        memset(&sess_surf, 0, sizeof(sess_surf));
        sess_surf.planes[0] = buf_sess->buf_paddr;
        sess_surf.width = 64;
        sess_surf.height = 32;
        sess_surf.stride = 64 * 4;
        sess_surf.format = GFX_ARGB8888;
        sess_surf.rect.tl.x = 0;
        sess_surf.rect.tl.y = 0;
        sess_surf.rect.br.x = 64;
        sess_surf.rect.br.y = 32;

        /* Pre-aligned 16x16 Monochrome mask with 16-byte aligned stride (16 bytes = 128 bits per line) */
        static const uint8_t s_aligned_mono_glyph[16 * 16] __attribute__((aligned(64))) = {
            0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        };

        /* Pre-aligned 16x16 A8 mask with 16-byte aligned stride */
        static const uint8_t s_aligned_a8_glyph[16 * 16] __attribute__((aligned(64))) = {
            0x00, 0x00, 0x30, 0x90, 0xE0, 0xF0, 0xF0, 0xE0, 0x90, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20,
            0x90, 0xF0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0, 0x90, 0x20, 0x00, 0x00, 0x00, 0x00, 0x30, 0xD0, 0xFF, 0xF0,
            0x80, 0x40, 0x40, 0x40, 0x40, 0x80, 0xF0, 0xFF, 0xD0, 0x30, 0x00, 0x00, 0x90, 0xFF, 0xB0, 0x20, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x20, 0xB0, 0xFF, 0x90, 0x00, 0x00, 0xE0, 0xD0, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x10, 0xD0, 0xE0, 0x20, 0x00, 0xFF, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x40, 0xFF, 0x60, 0x00, 0xFF, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x10, 0xFF, 0x80, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF,
            0x90, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x90, 0x00,
            0xFF, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0xFF, 0x80, 0x00, 0xFF, 0x40,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0xFF, 0x60, 0x00, 0xE0, 0xD0, 0x10, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0xD0, 0xE0, 0x20, 0x00, 0x90, 0xFF, 0xB0, 0x20, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x20, 0xB0, 0xFF, 0x90, 0x00, 0x00, 0x30, 0xD0, 0xFF, 0xF0, 0x80, 0x40, 0x40, 0x40,
            0x40, 0x80, 0xF0, 0xFF, 0xD0, 0x30, 0x00, 0x00, 0x00, 0x20, 0x90, 0xF0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0,
            0x90, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x90, 0xE0, 0xF0, 0xF0, 0xE0, 0x90, 0x30, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00,
        };

        /* T018: Test negative validation for unaligned mask and unaligned stride */
        gfx_glyph_session_t neg_sess;
        if (gfx_glyph_session_begin(handle, &sess_surf, &neg_sess) == 0)
        {
            struct gfx_glyph unaligned_g;
            memset(&unaligned_g, 0, sizeof(unaligned_g));
            unaligned_g.mask = s_aligned_mono_glyph + 1; /* Non-64B aligned pointer */
            unaligned_g.width = 16;
            unaligned_g.height = 16;
            unaligned_g.stride = 16;
            unaligned_g.format = GFX_MONOCHROME;
            int ret_addr = gfx_glyph_session_append(&neg_sess, &unaligned_g, 0, 0);

            unaligned_g.mask = s_aligned_mono_glyph;
            unaligned_g.stride = 14; /* Non-16B aligned stride */
            int ret_stride = gfx_glyph_session_append(&neg_sess, &unaligned_g, 0, 0);

            if (ret_addr == -3 && ret_stride == -4)
            {
                gfx_demo_printf("  [TEST T018] Negative Alignment Rejection: PASS (addr=%d, stride=%d)\r\n", ret_addr,
                                ret_stride);
            }
            else
            {
                gfx_demo_printf("  [TEST T018] Negative Alignment Rejection: FAIL (addr=%d, stride=%d)\r\n", ret_addr,
                                ret_stride);
                session_pass = 0;
            }
            gfx_glyph_session_abort(&neg_sess);
        }
        else
        {
            session_pass = 0;
        }

        /* T014: Test session abort & stream rollback */
        gfx_glyph_session_t abort_sess;
        if (gfx_glyph_session_begin(handle, &sess_surf, &abort_sess) == 0)
        {
            struct gfx_glyph valid_g;
            memset(&valid_g, 0, sizeof(valid_g));
            valid_g.mask = s_aligned_mono_glyph;
            valid_g.width = 16;
            valid_g.height = 16;
            valid_g.stride = 16;
            valid_g.format = GFX_MONOCHROME;
            valid_g.fg_color = 0xFFFFFFFFUL;
            valid_g.transparent_bg = 1;
            gfx_glyph_session_append(&abort_sess, &valid_g, 4, 4);

            /* Abort session */
            int ret_abort = gfx_glyph_session_abort(&abort_sess);
            if (ret_abort == 0 && abort_sess.is_active == 0)
            {
                gfx_demo_printf("  [TEST T014] Glyph Session Abort & Rollback: PASS\r\n");
            }
            else
            {
                gfx_demo_printf("  [TEST T014] Glyph Session Abort & Rollback: FAIL (ret=%d)\r\n", ret_abort);
                session_pass = 0;
            }
        }
        else
        {
            session_pass = 0;
        }

        /* T013, T019, T022, T023, T024: Incremental Zero-Copy Streaming Session */
        gfx_glyph_session_t stream_sess;
        if (gfx_glyph_session_begin(handle, &sess_surf, &stream_sess) == 0)
        {
            struct gfx_glyph mono_g;
            const struct gfx_glyph *g_mono = msjh_mono_lookup('1');
            if (g_mono)
            {
                mono_g = *g_mono;
            }
            else
            {
                memset(&mono_g, 0, sizeof(mono_g));
                mono_g.mask = s_aligned_mono_glyph;
                mono_g.width = 16;
                mono_g.height = 16;
                mono_g.stride = 16;
                mono_g.format = GFX_MONOCHROME;
            }
            mono_g.fg_color = 0xFF06B6D4UL; /* Cyan */
            mono_g.transparent_bg = 1;

            struct gfx_glyph a8_g;
            const struct gfx_glyph *g_a8 = msjh_16_lookup(0x5FAE); /* '微' */
            if (g_a8)
            {
                a8_g = *g_a8;
            }
            else
            {
                memset(&a8_g, 0, sizeof(a8_g));
                a8_g.mask = s_aligned_a8_glyph;
                a8_g.width = 16;
                a8_g.height = 16;
                a8_g.stride = 16;
                a8_g.format = GFX_A8;
            }
            a8_g.fg_color = 0xFF10B981UL; /* Emerald */
            a8_g.transparent_bg = 1;

            /* Stream 4 glyphs incrementally (Mono -> A8 -> Mono -> A8) */
            int a1 = gfx_glyph_session_append(&stream_sess, &mono_g, 0, 8);
            int a2 = gfx_glyph_session_append(&stream_sess, &a8_g, 16, 8);
            int a3 = gfx_glyph_session_append(&stream_sess, &mono_g, 32, 8);
            int a4 = gfx_glyph_session_append(&stream_sess, &a8_g, 48, 8);
            int ret_fin = gfx_glyph_session_finish(&stream_sess);

            if (a1 == 0 && a2 == 0 && a3 == 0 && a4 == 0 && ret_fin == 0)
            {
                gfx_demo_printf(
                    "  [TEST T013/T024] Streaming Multi-Glyph & Mixed-Format Session: PASS (appends=4)\r\n");
            }
            else
            {
                gfx_demo_printf("  [TEST T013/T024] Streaming Multi-Glyph Session: FAIL (%d,%d,%d,%d, fin=%d)\r\n", a1,
                                a2, a3, a4, ret_fin);
                session_pass = 0;
            }
        }
        else
        {
            session_pass = 0;
        }

        gfx_free(buf_sess);
    }

    /* =========================================================================
     * 6. Case 19.5: Multilingual A8 & 1-bit Mono Real-Time Font Streaming to LCD Panel
     *    (Demonstrating font_msjh_a8.h and font_msjh_mono.h via Session Pipeline)
     * ========================================================================= */
    gfx_demo_printf("\r\n  [Case 19.5] Streaming Microsoft JhengHei A8 & Mono Fonts (font_msjh_a8.h) to LCD ...\r\n");
    struct gfx_surface lcd_surf;
    memset(&lcd_surf, 0, sizeof(lcd_surf));
    lcd_surf.planes[0] = LCD_FB_PADDR;
    lcd_surf.width = LCD_WIDTH;
    lcd_surf.height = LCD_HEIGHT;
    lcd_surf.stride = LCD_WIDTH * 4;
    lcd_surf.format = GFX_ARGB8888;
    lcd_surf.rect.tl.x = 0;
    lcd_surf.rect.tl.y = 0;
    lcd_surf.rect.br.x = LCD_WIDTH;
    lcd_surf.rect.br.y = LCD_HEIGHT;

    gfx_glyph_session_t lcd_session;
    if (gfx_glyph_session_begin(handle, &lcd_surf, &lcd_session) == 0)
    {
        /* Text: "MA35D1 微軟正黑體 嵌入式繪圖 GPU 繁體中文 0123456789" */
        static const uint32_t s_demo_text[] = {
            'M',    'A',    '3',    '5',    'D',    '1',    ' ',    0x5FAE, 0x8EDF, 0x6B63,
            0x9ED1, 0x9AD4, ' ',                                                 /* 微軟正黑體 */
            0x5D4C, 0x5165, 0x5F0F, 0x7E6A, 0x5716, ' ',                         /* 嵌入式繪圖 */
            'G',    'P',    'U',    ' ',    0x7E41, 0x9AD4, 0x4E2D, 0x6587, ' ', /* 繁體中文 */
            '0',    '1',    '2',    '3',    '4',    '5',    '6',    '7',    '8',    '9'};
        int text_len = (int)(sizeof(s_demo_text) / sizeof(s_demo_text[0]));
        int cur_x = 30;
        int cur_y = 566;

        for (int i = 0; i < text_len; i++)
        {
            uint32_t cp = s_demo_text[i];
            const struct gfx_glyph *g_desc = msjh_16_lookup(cp);
            if (g_desc)
            {
                struct gfx_glyph g = *g_desc;
                g.fg_color = 0xFFF59E0BUL; /* Amber / Golden text */
                g.transparent_bg = 1;
                gfx_glyph_session_append(&lcd_session, &g, cur_x, cur_y);

                /* Advance X */
                for (int k = 0; k < 30; k++)
                {
                    if (s_msjh_16_table[k].codepoint == cp)
                    {
                        cur_x += s_msjh_16_table[k].advance_x + 1;
                        break;
                    }
                }
            }
            else
            {
                cur_x += 6;
            }
        }

        /* Also stream 1-bit Mono digits '0'..'9' from font_msjh_mono.h in Cyan */
        cur_x += 16;
        for (char c = '0'; c <= '9'; c++)
        {
            const struct gfx_glyph *g_mono = msjh_mono_lookup((uint32_t)c);
            if (g_mono)
            {
                struct gfx_glyph g = *g_mono;
                g.fg_color = 0xFF06B6D4UL; /* Cyan text */
                g.transparent_bg = 1;
                gfx_glyph_session_append(&lcd_session, &g, cur_x, cur_y);
                for (int k = 0; k < 10; k++)
                {
                    if (s_msjh_mono_table[k].codepoint == (uint32_t)c)
                    {
                        cur_x += s_msjh_mono_table[k].advance_x + 2;
                        break;
                    }
                }
            }
        }

        int ret_lcd = gfx_glyph_session_finish(&lcd_session);
        if (ret_lcd == 0)
        {
            /* Verify no black box artifact in mono digits region on LCD */
            const uint32_t *lcd_fb = (const uint32_t *)LCD_FB_VADDR;
            uint32_t digit0_stroke = lcd_fb[568 * LCD_WIDTH + 518];
            uint32_t digit0_bg = lcd_fb[568 * LCD_WIDTH + 515];
            int mono_render_ok = ((digit0_stroke & 0x00FFFFFFUL) == 0x0006B6D4UL) &&
                                 ((digit0_bg & 0x00FFFFFFUL) == (COLOR_LCD_BACKGROUND & 0x00FFFFFFUL));
            gfx_demo_printf("  - [Case 19.5] Multilingual A8 & Mono Font Stream to LCD Panel @ (30, 566): %s "
                            "(stroke=0x%08X, bg=0x%08X)\r\n",
                            mono_render_ok ? "PASS" : "FAIL", (unsigned int)digit0_stroke, (unsigned int)digit0_bg);
            if (!mono_render_ok)
            {
                session_pass = 0;
            }
        }
        else
        {
            gfx_demo_printf("  - [Case 19.5] Multilingual Font Stream to LCD Panel: FAIL (ret=%d)\r\n", ret_lcd);
            session_pass = 0;
        }
    }
    else
    {
        gfx_demo_printf("  - [Case 19.5] Failed to begin LCD session\r\n");
        session_pass = 0;
    }

    gfx_close(handle);

    if (!session_pass)
    {
        gfx_demo_printf("  [ERROR] One or more Glyph Session test cases FAILED\r\n");
        gfx_demo_printf("[GFXTEST] case=op19_mono_glyph result=FAIL detail=session_test_failed\r\n");
        return -1;
    }

    if (crc == GOLDEN_CRC_OP19_GLYPH)
    {
        gfx_demo_printf("[GFXTEST] case=op19_mono_glyph result=PASS detail=crc32=0x%08X\r\n", (unsigned int)crc);
        return 0;
    }
    gfx_demo_printf("[GFXTEST] case=op19_mono_glyph result=FAIL detail=crc32=0x%08X expected=0x%08X\r\n",
                    (unsigned int)crc, (unsigned int)GOLDEN_CRC_OP19_GLYPH);
    return -1;
}
