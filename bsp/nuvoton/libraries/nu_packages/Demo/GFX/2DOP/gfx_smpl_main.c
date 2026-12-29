/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* =========================================================================
 * Automated LCD Framebuffer Readback & Self-Verification
 * ========================================================================= */
void gfx_run_lcd_framebuffer_verify(int *out_pass, int *out_fail)
{
    const uint32_t *fb = (const uint32_t *)LCD_FB_VADDR;
    int fb_pass = 0;
    int fb_fail = 0;
    uint32_t fb_crc;

    static const struct
    {
        const char *name;
        int x;
        int y;
        uint32_t expected;
    } checks[] = {
        {"Op 2 Red Swatch", SWATCH_COL1_LEFT + 10, SWATCH_ROW1_TOP + 10, COLOR_SWATCH_RED},
        {"Op 2 Green Swatch", SWATCH_COL2_LEFT + 10, SWATCH_ROW1_TOP + 10, COLOR_SWATCH_GREEN},
        {"Op 2 Blue Swatch", SWATCH_COL3_LEFT + 10, SWATCH_ROW1_TOP + 10, COLOR_SWATCH_BLUE},
        {"Op 2 Amber Swatch", SWATCH_COL1_LEFT + 10, SWATCH_ROW2_TOP + 10, COLOR_SWATCH_AMBER},
        {"Op 2 Cyan Swatch", SWATCH_COL2_LEFT + 10, SWATCH_ROW2_TOP + 10, COLOR_SWATCH_CYAN},
        {"Op 2 Purple Swatch", SWATCH_COL3_LEFT + 10, SWATCH_ROW2_TOP + 10, COLOR_SWATCH_PURPLE},
        {"Op 2 Tile 7 100% Green", POS_OP2_ALPHA_X + 52, POS_OP2_ALPHA_Y + 4, 0xFF00FF00UL},
        {"Op 2 Tile 7 50% Dark", POS_OP2_ALPHA_X + 20, POS_OP2_ALPHA_Y + 4, 0xFF19A02AUL},
        {"Op 2 Tile 7 25% Light", POS_OP2_ALPHA_X + 12, POS_OP2_ALPHA_Y + 4, 0xFFBFFEBFUL},
        {"Op 3 Green Frame", POS_OP3_BLIT_X - 2, POS_OP3_BLIT_Y - 2, 0xFF34D399UL},
        {"Op 16 Red Line", POS_OP16_LINE_X + 20, POS_OP16_LINE_Y + 14, 0xFFEF4444UL},
        {"Op 17 Center Amber", POS_OP17_COLORKEY_X + 52 + 18, POS_OP17_COLORKEY_Y + 12 + 18, 0xFFF59E0BUL},
        {"Op 18 Green Border", POS_OP18_PATTERN_X, POS_OP18_PATTERN_Y, 0xFF10B981UL},
    };

    gfx_demo_printf("\r\n=====================================================\r\n");
    gfx_demo_printf("   Automated LCD Framebuffer Readback Self-Verify    \r\n");
    gfx_demo_printf("=====================================================\r\n");

    for (size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); i++)
    {
        uint32_t actual = fb[checks[i].y * LCD_WIDTH + checks[i].x];
        if (actual == checks[i].expected)
        {
            gfx_demo_printf("  [FB_CHECK] %-20s @ (%3d, %3d): 0x%08X (MATCH) -> PASS\r\n", checks[i].name, checks[i].x,
                            checks[i].y, (unsigned int)actual);
            fb_pass++;
        }
        else
        {
            gfx_demo_printf("  [FB_CHECK] %-20s @ (%3d, %3d): Actual=0x%08X Expected=0x%08X -> FAIL\r\n",
                            checks[i].name, checks[i].x, checks[i].y, (unsigned int)actual,
                            (unsigned int)checks[i].expected);
            fb_fail++;
        }
    }

    fb_crc = calculate_crc32((const uint8_t *)LCD_FB_VADDR, LCD_FB_SIZE_BYTES);
    if (fb_crc == GOLDEN_CRC_LCD_FULL_FRAMEBUFFER)
    {
        gfx_demo_printf("\r\n  >> Full LCD 1024x600 Framebuffer (%u Bytes) CRC32 = 0x%08X (MATCH) -> PASS\r\n",
                        (unsigned int)LCD_FB_SIZE_BYTES, (unsigned int)fb_crc);
    }
    else
    {
        gfx_demo_printf("\r\n  >> Full LCD 1024x600 Framebuffer CRC32 = 0x%08X (Expected: 0x%08X) -> FAIL\r\n",
                        (unsigned int)fb_crc, (unsigned int)GOLDEN_CRC_LCD_FULL_FRAMEBUFFER);
        fb_fail++;
    }

    gfx_demo_printf("  >> LCD Framebuffer Readback Verification: %d Passed, %d Failed\r\n", fb_pass, fb_fail);

    if (out_pass != RT_NULL)
    {
        *out_pass = fb_pass;
    }
    if (out_fail != RT_NULL)
    {
        *out_fail = fb_fail;
    }
}

/* =========================================================================
 * RT-Thread 2DOP Suite Runner & MSH Command
 * ========================================================================= */
int gfx_2dop_run(void)
{
    struct gfx_demo_fb_ctx fb_ctx;
    struct nu_gfx_info gfx_info;
    gfx_buf_t *buf_src;
    gfx_buf_t *probe_buf;
    int initial_pool_paddr;
    uint32_t *fb_ptr;
    int pass_count = 0;
    int fail_count = 0;
    int fb_pass = 0;
    int fb_fail = 0;

    (void)gfx_osal_stop_bg();

    gfx_demo_printf("\r\n=====================================================\r\n");
    gfx_demo_printf("   MA35 GC520L 2D GPU + RT-Thread LCD Verification   \r\n");
    gfx_demo_printf("   libgfx Build Date: %s\r\n", gfx_get_build_date());
    gfx_demo_printf("=====================================================\r\n");

    if (!nu_gfx_is_initialized() || (nu_gfx_get_info(&gfx_info) != RT_EOK))
    {
        gfx_demo_printf("[GFX 2DOP FAIL] drv_gfx is not initialized!\r\n");
        return -1;
    }

    gfx_demo_printf("[GFX Pool] VA=%p, PA=0x%08X, Size=%u KB, Model=0x%04X Rev=0x%04X\r\n", gfx_info.pool_vaddr,
                    (unsigned int)gfx_info.pool_paddr, (unsigned int)(gfx_info.pool_size >> 10),
                    (unsigned int)gfx_info.chip_model, (unsigned int)gfx_info.chip_rev);

    if (gfx_demo_fb_acquire(&fb_ctx) != RT_EOK)
    {
        gfx_demo_printf("[GFX 2DOP FAIL] Failed to acquire 1024x600 ARGB8888 framebuffer!\r\n");
        return -1;
    }

    g_gfx_smpl_fb_paddr = fb_ctx.fb_paddr;
    g_gfx_smpl_fb_vaddr = fb_ctx.fb_vaddr;

    gfx_demo_printf("[DISP FB] Mode=%s, FB_PA=0x%08X, FB_VA=0x%llX\r\n",
                    fb_ctx.direct_lcd ? "Direct-LCD (1024x600x32)" : "Offscreen-Staging",
                    (unsigned int)g_gfx_smpl_fb_paddr, (unsigned long long)g_gfx_smpl_fb_vaddr);

    fb_ptr = (uint32_t *)LCD_FB_VADDR;
    for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++)
    {
        fb_ptr[i] = COLOR_LCD_BACKGROUND;
    }
    rt_hw_dsb();

    buf_src = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
    if (buf_src == RT_NULL)
    {
        gfx_demo_printf("[GFX 2DOP FAIL] Failed to allocate 64x64 source pattern buffer!\r\n");
        gfx_demo_fb_release(&fb_ctx);
        return -1;
    }
    initial_pool_paddr = buf_src->buf_paddr;

    {
        uint32_t *p_src = (uint32_t *)buf_src->buf_vaddr;
        for (int y = 0; y < SAMPLE_TILE_H; y++)
        {
            for (int x = 0; x < SAMPLE_TILE_W; x++)
            {
                p_src[y * SAMPLE_TILE_W + x] = gfx_get_directional_pattern_pixel(x, y, SAMPLE_TILE_W, SAMPLE_TILE_H);
            }
        }
        (void)gfx_cache_op(buf_src, GFX_CACHE_CLEAN);
    }

    gfx_run_sample_step0_banners();

    (gfx_run_sample_op1_feature_query() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op2_clear() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op3_direct_blit(buf_src) == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op4_csc() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op5_stretch_blit(buf_src) == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op6_crop_rotate(buf_src) == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op7_all_blend_modes() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op8_global_alpha(buf_src) == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op9_dither(buf_src) == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op10_multi_blt() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op11_fast_copy(buf_src) == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op12_interrupt_test() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op13_sync_async_pipeline(buf_src) == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op14_cache_op() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op15_alloc_free_orthogonal_test() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op16_line_drawing() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op17_colorkey() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op18_pattern() == 0) ? pass_count++ : fail_count++;
    (gfx_run_sample_op19_glyph() == 0) ? pass_count++ : fail_count++;

    (void)gfx_free(buf_src);

    probe_buf = gfx_alloc(GFX_ALIGN64(64), 0);
    if ((probe_buf == RT_NULL) || (probe_buf->buf_paddr != initial_pool_paddr))
    {
        gfx_demo_printf("[GFX 2DOP FAIL] Bump-pool drift detected (initial=0x%08X, after=0x%08X)!\r\n",
                        (unsigned int)initial_pool_paddr, probe_buf ? (unsigned int)probe_buf->buf_paddr : 0U);
        fail_count++;
    }
    if (probe_buf != RT_NULL)
    {
        (void)gfx_free(probe_buf);
    }

    gfx_run_lcd_framebuffer_verify(&fb_pass, &fb_fail);
    gfx_demo_fb_present(&fb_ctx);
    gfx_demo_fb_release(&fb_ctx);

    gfx_demo_printf("[GFXTEST-END] pass=%d fail=%d fb_pass=%d fb_fail=%d\r\n", pass_count, fail_count, fb_pass,
                    fb_fail);

    if ((fail_count == 0) && (fb_fail == 0) && (pass_count == 19))
    {
        gfx_demo_printf("[GFX 2DOP PASS] ops=%d/19 fb_checks=%d/13 crc32=0x%08X\r\n", pass_count, fb_pass,
                        (unsigned int)GOLDEN_CRC_LCD_FULL_FRAMEBUFFER);
        return 0;
    }

    gfx_demo_printf("[GFX 2DOP FAIL] pass=%d fail=%d fb_pass=%d fb_fail=%d\r\n", pass_count, fail_count, fb_pass,
                    fb_fail);
    return -1;
}

static int gfx_2dop_demo(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    return gfx_2dop_run();
}
MSH_CMD_EXPORT_ALIAS(gfx_2dop_demo, nu_gfx_2dop_demo, Run MA35 GC520L 19 - op 2D GPU & golden CRC32 verification);
