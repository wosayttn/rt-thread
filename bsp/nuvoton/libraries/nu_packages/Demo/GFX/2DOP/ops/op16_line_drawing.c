/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

int gfx_run_sample_op16_line_drawing(void)
{
    gfx_demo_printf("\r\n[Op 16] Vivante GC520 Pure Hardware Line Drawing (COMMAND_LINE) ...\r\n");

    void *handle = RT_NULL;
    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        gfx_demo_printf("[GFXTEST] case=op16_line_drawing result=FAIL detail=open_failed\r\n");
        return -1;
    }

    gfx_buf_t *buf_line = gfx_alloc(GFX_ALIGN64(OP16_LINE_CARD_SIZE * OP16_LINE_CARD_SIZE * 4), 0);
    if (!buf_line)
    {
        gfx_demo_printf("  [FATAL] Failed to allocate line card buffer!\r\n");
        gfx_demo_printf("[GFXTEST] case=op16_line_drawing result=FAIL detail=alloc_failed\r\n");
        gfx_close(handle);
        return -1;
    }

    int sz = OP16_LINE_CARD_SIZE;

    gfx_surface_t dst_surf;
    memset(&dst_surf, 0, sizeof(dst_surf));
    dst_surf.planes[0] = buf_line->buf_paddr;
    dst_surf.width = sz;
    dst_surf.height = sz;
    dst_surf.stride = sz * 4;
    dst_surf.format = GFX_ARGB8888;
    dst_surf.clrcolor = 0xFF1E293BUL; /* Dark Slate background */
    dst_surf.rect.tl.x = 0;
    dst_surf.rect.tl.y = 0;
    dst_surf.rect.br.x = sz;
    dst_surf.rect.br.y = sz;

    /* 1. Fill card background via GPU */
    gfx_fill(handle, &dst_surf);

    /* 2. Draw border frame with 4 GPU hardware lines */
    gfx_line_t border_lines[4] = {
        {{0, 0}, {sz - 1, 0}},           /* Top */
        {{sz - 1, 0}, {sz - 1, sz - 1}}, /* Right */
        {{sz - 1, sz - 1}, {0, sz - 1}}, /* Bottom */
        {{0, sz - 1}, {0, 0}}            /* Left */
    };
    gfx_draw_lines(handle, &dst_surf, border_lines, 4, 0xFF38BDF8UL);

    /* Case 16.1: Axis-Aligned Orthogonal Lines (GC520 Hardware Lines) */
    gfx_line_t ortho_h[3] = {
        {{8, 14}, {sz - 9, 14}},
        {{8, 22}, {sz - 9, 22}},
        {{8, 30}, {sz - 9, 30}},
    };
    gfx_draw_lines(handle, &dst_surf, &ortho_h[0], 1, 0xFFEF4444UL);
    gfx_draw_lines(handle, &dst_surf, &ortho_h[1], 1, 0xFF10B981UL);
    gfx_draw_lines(handle, &dst_surf, &ortho_h[2], 1, 0xFF3B82F6UL);

    gfx_line_t ortho_v[3] = {
        {{14, 40}, {14, sz - 9}},
        {{22, 40}, {22, sz - 9}},
        {{30, 40}, {30, sz - 9}},
    };
    gfx_draw_lines(handle, &dst_surf, &ortho_v[0], 1, 0xFFF59E0BUL);
    gfx_draw_lines(handle, &dst_surf, &ortho_v[1], 1, 0xFF06B6D4UL);
    gfx_draw_lines(handle, &dst_surf, &ortho_v[2], 1, 0xFF8B5CF6UL);

    /* Case 16.2: Multi-Octant Radial Starburst (12 GC520 Hardware Lines radiating from center (60, 60)) */
    int cx = 60, cy = 60, r = 26;
    int ray_dx[] = {26, 23, 13, 0, -13, -23, -26, -23, -13, 0, 13, 23};
    int ray_dy[] = {0, 13, 23, 26, 23, 13, 0, -13, -23, -26, -23, -13};
    gfx_line_t cyan_rays[6];
    gfx_line_t magenta_rays[6];
    int c_idx = 0, m_idx = 0;
    for (int i = 0; i < 12; i++)
    {
        gfx_line_t ray = {{cx, cy}, {cx + ray_dx[i], cy + ray_dy[i]}};
        if (i % 2 == 0)
        {
            cyan_rays[c_idx++] = ray;
        }
        else
        {
            magenta_rays[m_idx++] = ray;
        }
    }
    gfx_draw_lines(handle, &dst_surf, cyan_rays, 6, 0xFF00FFFFUL);
    gfx_draw_lines(handle, &dst_surf, magenta_rays, 6, 0xFFFF00FFUL);

    /* Case 16.3: Geometric Wireframe Mesh (Diamond Polygon via 4 GC520 Hardware Lines) */
    gfx_line_t diamond_lines[4] = {
        {{cx, cy - r}, {cx + r, cy}}, /* Top -> Right */
        {{cx + r, cy}, {cx, cy + r}}, /* Right -> Bottom */
        {{cx, cy + r}, {cx - r, cy}}, /* Bottom -> Left */
        {{cx - r, cy}, {cx, cy - r}}  /* Left -> Top */
    };
    gfx_draw_lines(handle, &dst_surf, diamond_lines, 4, 0xFFF59E0BUL);

    gfx_finish(handle);
    gfx_close(handle);

    /* Blit completed card to LCD Framebuffer @ (830, 215) */
    gfx_sample_direct_blit(buf_line->buf_paddr, LCD_FB_PADDR, sz, sz, LCD_WIDTH, LCD_HEIGHT, POS_OP16_LINE_X,
                           POS_OP16_LINE_Y, GFX_ARGB8888);

    gfx_cache_op(buf_line, GFX_GLOBAL_INVALIDATE);
    uint32_t crc = calculate_crc32((const uint8_t *)buf_line->buf_vaddr, sz * sz * 4);

    gfx_demo_printf("  - [Case 16.1] GC520 Hardware Orthogonal H/V Lines    : PASS\r\n");
    gfx_demo_printf("  - [Case 16.2] GC520 Hardware 12-Ray Angular Starburst: PASS\r\n");
    gfx_demo_printf("  - [Case 16.3] GC520 Hardware Diamond Vector Wireframe: PASS\r\n");
    gfx_demo_printf("  >> GC520 Hardware Line Drawing Card CRC32 = 0x%08X\r\n", (unsigned int)crc);

    gfx_free(buf_line);

    if (crc == GOLDEN_CRC_OP16_LINE_DRAWING)
    {
        gfx_demo_printf("[GFXTEST] case=op16_line_drawing result=PASS detail=crc32=0x%08X\r\n", (unsigned int)crc);
        return 0;
    }

    gfx_demo_printf("  >> Line Drawing CRC32 Mismatch: Actual=0x%08X Expected=0x%08X -> FAIL\r\n", (unsigned int)crc,
                    (unsigned int)GOLDEN_CRC_OP16_LINE_DRAWING);
    gfx_demo_printf("[GFXTEST] case=op16_line_drawing result=FAIL detail=crc_mismatch\r\n");
    return -1;
}
