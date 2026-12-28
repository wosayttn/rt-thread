/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* --- Op 6: ROI Cropping, Hardware Rotation, Flip & Window Clipping --- */
int gfx_run_sample_op6_crop_rotate(gfx_buf_t *buf_src)
{
    gfx_demo_printf("\r\n[Op 6] ROI Cropping, 4-Way Rotation, Flip & Dest Clipping ...\r\n");
    if (!buf_src)
    {
        return -1;
    }

    gfx_buf_t *buf_rot = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
    gfx_buf_t *buf_crop = gfx_alloc(GFX_ALIGN64(32 * 32 * 4), 0);
    gfx_buf_t *buf_clip = gfx_alloc(GFX_ALIGN64(48 * 48 * 4), 0);
    if (!buf_rot || !buf_crop || !buf_clip)
    {
        if (buf_clip)
        {
            gfx_free(buf_clip);
        }
        if (buf_crop)
        {
            gfx_free(buf_crop);
        }
        if (buf_rot)
        {
            gfx_free(buf_rot);
        }
        return -1;
    }

    /* Case 6.1: 90-degree Rotation (Off-Screen & Golden CRC) */
    int ret90 = gfx_sample_crop_and_rotate(buf_src->buf_paddr, buf_rot->buf_paddr, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H,
                                           SAMPLE_TILE_W, SAMPLE_TILE_H, SAMPLE_TILE_W, SAMPLE_TILE_H, 0, 0,
                                           SAMPLE_TILE_W, SAMPLE_TILE_H, GFX_ROTATION_90, GFX_ARGB8888);

    /* Draw 6 orientations on LCD: 3 columns x 2 rows */
    gfx_sample_crop_and_rotate(buf_src->buf_paddr, LCD_FB_PADDR, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H, SAMPLE_TILE_W,
                               SAMPLE_TILE_H, LCD_WIDTH, LCD_HEIGHT, POS_OP6_ROT0_X, POS_OP6_ROTATE_ROW1_Y,
                               SAMPLE_TILE_W, SAMPLE_TILE_H, GFX_ROTATION_0, GFX_ARGB8888);
    gfx_sample_crop_and_rotate(buf_src->buf_paddr, LCD_FB_PADDR, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H, SAMPLE_TILE_W,
                               SAMPLE_TILE_H, LCD_WIDTH, LCD_HEIGHT, POS_OP6_ROT90_X, POS_OP6_ROTATE_ROW1_Y,
                               SAMPLE_TILE_W, SAMPLE_TILE_H, GFX_ROTATION_90, GFX_ARGB8888);
    gfx_sample_crop_and_rotate(buf_src->buf_paddr, LCD_FB_PADDR, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H, SAMPLE_TILE_W,
                               SAMPLE_TILE_H, LCD_WIDTH, LCD_HEIGHT, POS_OP6_ROT180_X, POS_OP6_ROTATE_ROW1_Y,
                               SAMPLE_TILE_W, SAMPLE_TILE_H, GFX_ROTATION_180, GFX_ARGB8888);
    gfx_sample_crop_and_rotate(buf_src->buf_paddr, LCD_FB_PADDR, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H, SAMPLE_TILE_W,
                               SAMPLE_TILE_H, LCD_WIDTH, LCD_HEIGHT, POS_OP6_ROT270_X, POS_OP6_ROTATE_ROW2_Y,
                               SAMPLE_TILE_W, SAMPLE_TILE_H, GFX_ROTATION_270, GFX_ARGB8888);
    gfx_sample_crop_and_rotate(buf_src->buf_paddr, LCD_FB_PADDR, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H, SAMPLE_TILE_W,
                               SAMPLE_TILE_H, LCD_WIDTH, LCD_HEIGHT, POS_OP6_FLIP_H_X, POS_OP6_ROTATE_ROW2_Y,
                               SAMPLE_TILE_W, SAMPLE_TILE_H, GFX_FLIP_H, GFX_ARGB8888);
    gfx_sample_crop_and_rotate(buf_src->buf_paddr, LCD_FB_PADDR, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H, SAMPLE_TILE_W,
                               SAMPLE_TILE_H, LCD_WIDTH, LCD_HEIGHT, POS_OP6_FLIP_V_X, POS_OP6_ROTATE_ROW2_Y,
                               SAMPLE_TILE_W, SAMPLE_TILE_H, GFX_FLIP_V, GFX_ARGB8888);

    /* Case 6.2: Source ROI Cropping (Center 32x32 from 64x64 @ x:16, y:16) */
    int ret_crop = gfx_sample_crop_and_rotate(buf_src->buf_paddr, buf_crop->buf_paddr, 16, 16, 32, 32, SAMPLE_TILE_W,
                                              SAMPLE_TILE_H, 32, 32, 0, 0, 32, 32, GFX_ROTATION_0, GFX_ARGB8888);

    /* Render 32x32 Central Crop on LCD */
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, POS_OP6_CROP1_X - 2, POS_OP6_CROP1_Y - 2,
                     POS_OP6_CROP1_X + 32 + 2, POS_OP6_CROP1_Y + 32 + 2, 0xFFF59E0BUL, GFX_ARGB8888);
    gfx_sample_crop_and_rotate(buf_src->buf_paddr, LCD_FB_PADDR, 16, 16, 32, 32, SAMPLE_TILE_W, SAMPLE_TILE_H,
                               LCD_WIDTH, LCD_HEIGHT, POS_OP6_CROP1_X, POS_OP6_CROP1_Y, 32, 32, GFX_ROTATION_0,
                               GFX_ARGB8888);

    /* Render 32x32 Crop with 90° rotation on LCD */
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, POS_OP6_CROP2_X - 2, POS_OP6_CROP2_Y - 2,
                     POS_OP6_CROP2_X + 32 + 2, POS_OP6_CROP2_Y + 32 + 2, 0xFFF59E0BUL, GFX_ARGB8888);
    gfx_sample_crop_and_rotate(buf_src->buf_paddr, LCD_FB_PADDR, 16, 16, 32, 32, SAMPLE_TILE_W, SAMPLE_TILE_H,
                               LCD_WIDTH, LCD_HEIGHT, POS_OP6_CROP2_X, POS_OP6_CROP2_Y, 32, 32, GFX_ROTATION_90,
                               GFX_ARGB8888);

    /* Case 6.3: Destination Hardware Window Clipping (Clip 64x64 Blit into 48x48 aperture) */
    int ret_clip = gfx_sample_crop_and_rotate(buf_src->buf_paddr, buf_clip->buf_paddr, 0, 0, 48, 48, SAMPLE_TILE_W,
                                              SAMPLE_TILE_H, 48, 48, 0, 0, 48, 48, GFX_ROTATION_0, GFX_ARGB8888);

    /* Render 48x48 Aperture Clipped Blit on LCD with Emerald Green Frame */
    gfx_sample_clear(LCD_FB_PADDR, LCD_WIDTH, LCD_HEIGHT, POS_OP6_CLIP_X - 2, POS_OP6_CLIP_Y - 2,
                     POS_OP6_CLIP_X + 48 + 2, POS_OP6_CLIP_Y + 48 + 2, 0xFF10B981UL, GFX_ARGB8888);
    gfx_sample_crop_and_rotate(buf_src->buf_paddr, LCD_FB_PADDR, 8, 8, 48, 48, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH,
                               LCD_HEIGHT, POS_OP6_CLIP_X, POS_OP6_CLIP_Y, 48, 48, GFX_ROTATION_0, GFX_ARGB8888);

    gfx_cache_op(buf_rot, GFX_GLOBAL_INVALIDATE);
    gfx_cache_op(buf_crop, GFX_GLOBAL_INVALIDATE);
    gfx_cache_op(buf_clip, GFX_GLOBAL_INVALIDATE);

    uint32_t crc_rot = calculate_crc32((const uint8_t *)buf_rot->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);
    uint32_t crc_crop = calculate_crc32((const uint8_t *)buf_crop->buf_vaddr, 32 * 32 * 4);
    uint32_t crc_clip = calculate_crc32((const uint8_t *)buf_clip->buf_vaddr, 48 * 48 * 4);

    int rot_ok = (ret90 == 0) && (crc_rot == GOLDEN_CRC_OP6_ROTATE90);
    int crop_ok = (ret_crop == 0) && (crc_crop == GOLDEN_CRC_OP6_CROP32);
    int clip_ok = (ret_clip == 0) && (crc_clip == GOLDEN_CRC_OP6_CLIP48);

    gfx_demo_printf("  - [Case 6.1] 4-Way Rotate & H/V Flip (64x64) : CRC32 = 0x%08X (Expected: 0x%08X) -> %s\r\n",
                    (unsigned int)crc_rot, (unsigned int)GOLDEN_CRC_OP6_ROTATE90, rot_ok ? "PASS" : "FAIL");
    gfx_demo_printf("  - [Case 6.2] Source ROI Cropping (32x32 Core) : CRC32 = 0x%08X (Expected: 0x%08X) -> %s\r\n",
                    (unsigned int)crc_crop, (unsigned int)GOLDEN_CRC_OP6_CROP32, crop_ok ? "PASS" : "FAIL");
    gfx_demo_printf("  - [Case 6.3] Hardware Dest Clipping (48x48)   : CRC32 = 0x%08X (Expected: 0x%08X) -> %s\r\n",
                    (unsigned int)crc_clip, (unsigned int)GOLDEN_CRC_OP6_CLIP48, clip_ok ? "PASS" : "FAIL");

    gfx_free(buf_clip);
    gfx_free(buf_crop);
    gfx_free(buf_rot);

    if (rot_ok && crop_ok && clip_ok)
    {
        gfx_demo_printf("[GFXTEST] case=op6_crop_rotate result=PASS detail=all_crop_rotate_clip_cases_verified\r\n");
        return 0;
    }

    gfx_demo_printf(
        "[GFXTEST] case=op6_crop_rotate result=FAIL detail=rot_crc=0x%08X,crop_crc=0x%08X,clip_crc=0x%08X\r\n",
        (unsigned int)crc_rot, (unsigned int)crc_crop, (unsigned int)crc_clip);
    return -1;
}
