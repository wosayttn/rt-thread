/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* --- Op 10: Multi-Source Layer Composition on LCD (Variable Block Size & Rotation) --- */
int gfx_run_sample_op10_multi_blt(void)
{
    gfx_demo_printf("\r\n[Op 10] Multi-Source Layer Blit (3 Layers to LCD @ x:%d, "
                    "y:%d) ...\r\n",
                    POS_OP10_MULTI_BLT_X, POS_OP10_MULTI_BLT_Y);
    int layer_w = 36;
    int layer_h = 36;
    gfx_buf_t *buf_l0 = gfx_alloc(GFX_ALIGN64(layer_w * layer_h * 4), 0);
    gfx_buf_t *buf_l1 = gfx_alloc(GFX_ALIGN64(layer_w * layer_h * 4), 0);
    gfx_buf_t *buf_l2 = gfx_alloc(GFX_ALIGN64(layer_w * layer_h * 4), 0);
    gfx_buf_t *buf_l3 = gfx_alloc(GFX_ALIGN64(layer_w * layer_h * 4), 0);
    gfx_buf_t *buf_mul_dst = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
    gfx_buf_t *buf_rot_dst = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);

    int all_passed = 1;

    if (buf_l0 && buf_l1 && buf_l2 && buf_l3 && buf_mul_dst && buf_rot_dst)
    {
        uint32_t *p0 = (uint32_t *)buf_l0->buf_vaddr;
        uint32_t *p1 = (uint32_t *)buf_l1->buf_vaddr;
        uint32_t *p2 = (uint32_t *)buf_l2->buf_vaddr;
        uint32_t *p3 = (uint32_t *)buf_l3->buf_vaddr;
        uint32_t *pd = (uint32_t *)buf_mul_dst->buf_vaddr;
        for (int y = 0; y < layer_h; y++)
        {
            for (int x = 0; x < layer_w; x++)
            {
                int idx = y * layer_w + x;
                /* Layer 0: Red 50% base with Bright Top-Left Corner Notch */
                p0[idx] = (x + y < 14) ? 0xFFFF3333 : 0x80800000;
                /* Layer 1: Green 50% base with Solid Left Bar */
                p1[idx] = (x < 10) ? 0xFF33FF33 : 0x80008000;
                /* Layer 2: Blue 50% base with Top Triangle Arrow */
                p2[idx] = (y < 16 && (x >= 18 - y) && (x <= 18 + y)) ? 0xFF00FFFF : 0x80000080;
                /* Layer 3: Yellow 50% base with Top Strip */
                p3[idx] = (y < 8) ? 0xFFFFCC00 : 0x80808000;
            }
        }
        for (int y = 0; y < SAMPLE_TILE_H; y++)
        {
            for (int x = 0; x < SAMPLE_TILE_W; x++)
            {
                pd[y * SAMPLE_TILE_W + x] = (((x / 8) + (y / 8)) % 2 == 0) ? 0xFF1E293B : 0xFF334155;
            }
        }
        gfx_cache_op(buf_l0, GFX_CACHE_CLEAN);
        gfx_cache_op(buf_l1, GFX_CACHE_CLEAN);
        gfx_cache_op(buf_l2, GFX_CACHE_CLEAN);
        gfx_cache_op(buf_l3, GFX_CACHE_CLEAN);
        gfx_cache_op(buf_mul_dst, GFX_CACHE_CLEAN);

        /* --- Case 10.1: Standard 3-Layer Composition --- */
        int src_ptrs[OP10_NUM_LAYERS] = {buf_l0->buf_paddr, buf_l1->buf_paddr, buf_l2->buf_paddr};
        int ret =
            gfx_sample_multi_layer_blit(src_ptrs, buf_mul_dst->buf_paddr, OP10_NUM_LAYERS, layer_w, layer_h, 0, 0);
        gfx_cache_op(buf_mul_dst, GFX_GLOBAL_INVALIDATE);

        /* Direct 1:1 Blit the standard unrotated multi-layer composite to LCD panel */
        gfx_sample_direct_blit(buf_mul_dst->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH,
                               LCD_HEIGHT, POS_OP10_MULTI_BLT_X, POS_OP10_MULTI_BLT_Y, GFX_ARGB8888);

        uint32_t crc_std = calculate_crc32((const uint8_t *)buf_mul_dst->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);

        {
            const uint32_t *fb = (const uint32_t *)LCD_FB_VADDR;
            int ox = POS_OP10_MULTI_BLT_X;
            int oy = POS_OP10_MULTI_BLT_Y;
            uint32_t px_r = fb[(oy + 12) * LCD_WIDTH + (ox + 12)];
            uint32_t px_g = fb[(oy + 12) * LCD_WIDTH + (ox + 50)];
            uint32_t px_b = fb[(oy + 50) * LCD_WIDTH + (ox + 32)];
            uint32_t px_r_in = fb[(oy + 12) * LCD_WIDTH + (ox + 4)];
            uint32_t px_r_out = fb[(oy + 12) * LCD_WIDTH + (ox + 3)];
            uint32_t px_g_in = fb[(oy + 12) * LCD_WIDTH + (ox + 59)];
            uint32_t px_g_out = fb[(oy + 12) * LCD_WIDTH + (ox + 60)];
            uint32_t px_b_in = fb[(oy + 59) * LCD_WIDTH + (ox + 32)];
            uint32_t px_b_out = fb[(oy + 60) * LCD_WIDTH + (ox + 32)];
            int r_ok = (((px_r >> 16) & 0xFF) >= 0x80) && (((px_r >> 16) & 0xFF) > ((px_r >> 8) & 0xFF));
            int g_ok = (((px_g >> 8) & 0xFF) >= 0x80) && (((px_g >> 8) & 0xFF) > ((px_g >> 16) & 0xFF));
            int b_ok = ((px_b & 0xFF) >= 0x80) && ((px_b & 0xFF) > ((px_b >> 16) & 0xFF));
            int size_ok = (((px_r_in >> 16) & 0xFF) >= 0x80) && (((px_r_out >> 16) & 0xFF) < 0x70) &&
                          (((px_g_in >> 8) & 0xFF) >= 0x80) && (((px_g_out >> 8) & 0xFF) < 0x70) &&
                          ((px_b_in & 0xFF) >= 0x80) && ((px_b_out & 0xFF) < 0x70);
            if (ret != 0 || !r_ok || !g_ok || !b_ok || !size_ok)
            {
                all_passed = 0;
            }
        }

        /* --- Case 10.2: Advanced Variable Block Size (32x32 & 64x64) --- */
        int src_4ptrs[4] = {buf_l0->buf_paddr, buf_l1->buf_paddr, buf_l2->buf_paddr, buf_l3->buf_paddr};

        for (int y = 0; y < SAMPLE_TILE_H; y++)
        {
            for (int x = 0; x < SAMPLE_TILE_W; x++)
            {
                pd[y * SAMPLE_TILE_W + x] = (((x / 8) + (y / 8)) % 2 == 0) ? 0xFF1E293B : 0xFF334155;
            }
        }
        gfx_cache_op(buf_mul_dst, GFX_CACHE_CLEAN);

        gfx_multi_blt_cfg_t cfg_32x32 = {
            .block_w = GFX_BLOCK_W_32, .block_h = GFX_BLOCK_H_32, .walk_dir = GFX_WALK_RIGHT_BOTTOM};
        int ret_vb32 = gfx_sample_multi_layer_blit_ex(src_4ptrs, buf_mul_dst->buf_paddr, 4, layer_w, layer_h, 0, 0,
                                                      &cfg_32x32, NULL, GFX_ROTATION_0);
        gfx_cache_op(buf_mul_dst, GFX_GLOBAL_INVALIDATE);
        uint32_t crc_vb32 = calculate_crc32((const uint8_t *)buf_mul_dst->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);

        for (int y = 0; y < SAMPLE_TILE_H; y++)
        {
            for (int x = 0; x < SAMPLE_TILE_W; x++)
            {
                pd[y * SAMPLE_TILE_W + x] = (((x / 8) + (y / 8)) % 2 == 0) ? 0xFF1E293B : 0xFF334155;
            }
        }
        gfx_cache_op(buf_mul_dst, GFX_CACHE_CLEAN);

        gfx_multi_blt_cfg_t cfg_64x64 = {
            .block_w = GFX_BLOCK_W_64, .block_h = GFX_BLOCK_H_64, .walk_dir = GFX_WALK_RIGHT_BOTTOM};
        int ret_vb64 = gfx_sample_multi_layer_blit_ex(src_4ptrs, buf_mul_dst->buf_paddr, 4, layer_w, layer_h, 0, 0,
                                                      &cfg_64x64, NULL, GFX_ROTATION_0);
        gfx_cache_op(buf_mul_dst, GFX_GLOBAL_INVALIDATE);
        uint32_t crc_vb64 = calculate_crc32((const uint8_t *)buf_mul_dst->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);

        /* --- Case 10.3: Multi-Source Composition with 90° Rotation --- */
        uint32_t *p_rot = (uint32_t *)buf_rot_dst->buf_vaddr;
        for (int y = 0; y < SAMPLE_TILE_H; y++)
        {
            for (int x = 0; x < SAMPLE_TILE_W; x++)
            {
                p_rot[y * SAMPLE_TILE_W + x] = (((x / 8) + (y / 8)) % 2 == 0) ? 0xFF1E293B : 0xFF334155;
            }
        }
        gfx_cache_op(buf_rot_dst, GFX_CACHE_CLEAN);

        enum gfx_rotation src_rots[3] = {GFX_ROTATION_90, GFX_ROTATION_90, GFX_ROTATION_90};
        gfx_multi_blt_cfg_t cfg_rot = {
            .block_w = GFX_BLOCK_W_32, .block_h = GFX_BLOCK_H_64, .walk_dir = GFX_WALK_BOTTOM_RIGHT};
        int ret_rot = gfx_sample_multi_layer_blit_ex(src_ptrs, buf_rot_dst->buf_paddr, 3, layer_w, layer_h, 0, 0,
                                                     &cfg_rot, src_rots, GFX_ROTATION_90);
        gfx_cache_op(buf_rot_dst, GFX_GLOBAL_INVALIDATE);
        uint32_t crc_rot = calculate_crc32((const uint8_t *)buf_rot_dst->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);

        /* Direct 1:1 Blit the 90° rotated multi-layer composite to LCD panel side-by-side */
        gfx_sample_direct_blit(buf_rot_dst->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH,
                               LCD_HEIGHT, POS_OP10_ROT_BLT_X, POS_OP10_ROT_BLT_Y, GFX_ARGB8888);

        int std_ok = (ret == 0) && (crc_std == GOLDEN_CRC_OP10_MULTI_BLT);
        int vb_ok = (ret_vb32 == 0) && (ret_vb64 == 0) && (crc_vb32 == GOLDEN_CRC_OP10_VAR_BLOCK_64X64) &&
                    (crc_vb64 == GOLDEN_CRC_OP10_VAR_BLOCK_64X64);
        int rot_ok = (ret_rot == 0) && (crc_rot == GOLDEN_CRC_OP10_MULTI_ROT90);

        gfx_demo_printf("  - Op 10.1 Standard 3-Layer CRC32: 0x%08X (Expected: 0x%08X) -> %s\r\n",
                        (unsigned int)crc_std, (unsigned int)GOLDEN_CRC_OP10_MULTI_BLT, std_ok ? "PASS" : "FAIL");
        gfx_demo_printf(
            "  - Op 10.2 Variable Block 32x32 CRC32: 0x%08X, 64x64 CRC32: 0x%08X (Expected: 0x%08X) -> %s\r\n",
            (unsigned int)crc_vb32, (unsigned int)crc_vb64, (unsigned int)GOLDEN_CRC_OP10_VAR_BLOCK_64X64,
            vb_ok ? "PASS" : "FAIL");
        gfx_demo_printf("  - Op 10.3 Rotated 90° Multi-Blt CRC32: 0x%08X (Expected: 0x%08X) -> %s\r\n",
                        (unsigned int)crc_rot, (unsigned int)GOLDEN_CRC_OP10_MULTI_ROT90, rot_ok ? "PASS" : "FAIL");

        gfx_free(buf_rot_dst);
        gfx_free(buf_mul_dst);
        gfx_free(buf_l3);
        gfx_free(buf_l2);
        gfx_free(buf_l1);
        gfx_free(buf_l0);

        if (all_passed && std_ok && vb_ok && rot_ok)
        {
            gfx_demo_printf("[GFXTEST] case=op10_multi_blt result=PASS "
                            "detail=lcd_geometry,var_block_crc=0x%08X,rot_crc=0x%08X\r\n",
                            (unsigned int)crc_vb64, (unsigned int)crc_rot);
            return 0;
        }

        gfx_demo_printf("[GFXTEST] case=op10_multi_blt result=FAIL detail=crc_mismatch\r\n");
        return -1;
    }

    if (buf_rot_dst)
    {
        gfx_free(buf_rot_dst);
    }
    if (buf_mul_dst)
    {
        gfx_free(buf_mul_dst);
    }
    if (buf_l3)
    {
        gfx_free(buf_l3);
    }
    if (buf_l2)
    {
        gfx_free(buf_l2);
    }
    if (buf_l1)
    {
        gfx_free(buf_l1);
    }
    if (buf_l0)
    {
        gfx_free(buf_l0);
    }

    gfx_demo_printf("[GFXTEST] case=op10_multi_blt result=FAIL detail=alloc_failed\r\n");
    return -1;
}
