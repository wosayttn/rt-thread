/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __GFX_SMPL_COMMON_H__
#define __GFX_SMPL_COMMON_H__

#include <rtconfig.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_gfx.h"
#include "libgfx.h"
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * 1. Hardware MMIO & Memory Base Addresses
 * ========================================================================= */
#define LCD_WIDTH 1024
#define LCD_HEIGHT 600
#define LCD_FB_SIZE_BYTES (LCD_WIDTH * LCD_HEIGHT * 4)

#define GFX_ALIGN64(sz) ((int)RT_ALIGN((rt_uint32_t)(sz), 64U))

extern rt_uint32_t g_gfx_smpl_fb_paddr;
extern uintptr_t g_gfx_smpl_fb_vaddr;

#define LCD_FB_PADDR ((int)g_gfx_smpl_fb_paddr)
#define LCD_FB_VADDR (g_gfx_smpl_fb_vaddr)

struct gfx_demo_fb_ctx
{
    rt_device_t lcd_dev;
    struct rt_device_graphic_info lcd_info;
    void *staging_raw;
    rt_uint32_t fb_paddr;
    uintptr_t fb_vaddr;
    rt_bool_t direct_lcd;
};

/* =========================================================================
 * 2. GUI Color Palette Definitions (32-bit ARGB8888 / RGBA8888)
 * ========================================================================= */
#define COLOR_LCD_BACKGROUND 0xFF0F172AUL     /* Dark Slate Navy */
#define COLOR_BANNER_SLATE_BLUE 0xFF1E293BUL  /* UI Slate Blue */
#define COLOR_BANNER_CYAN_ACCENT 0xFF06B6D4UL /* Bright Cyan Line */
#define COLOR_BANNER_BLUE_ACCENT 0xFF3B82F6UL /* Royal Blue Accent */

#define COLOR_SWATCH_RED 0xFFEF4444UL
#define COLOR_SWATCH_GREEN 0xFF10B981UL
#define COLOR_SWATCH_BLUE 0xFF3B82F6UL
#define COLOR_SWATCH_AMBER 0xFFF59E0BUL
#define COLOR_SWATCH_CYAN 0xFF06B6D4UL
#define COLOR_SWATCH_PURPLE 0xFF8B5CF6UL
#define COLOR_SOLID_BLUE 0x0000FFFFUL

#define CHECK_COLOR_LIGHT 0xFFFFFFFFUL
#define CHECK_COLOR_DARK 0xFF334155UL

#define PATTERN_COLOR_MAGENTA 0xFFFF00FFUL
#define PATTERN_COLOR_CYAN 0xFF00FFFFUL
#define PATTERN_COLOR_GRAY_FILL 0x55555555UL

/* =========================================================================
 * 3. Sample Tile Geometry & LCD Layout Coordinates
 * ========================================================================= */
#define SAMPLE_TILE_W 64
#define SAMPLE_TILE_H 64

/* Swatch Geometry (Op 2: 2 rows x 3 cols @ top-left) */
#define SWATCH_W 56
#define SWATCH_H 56
#define SWATCH_ROW1_TOP 25
#define SWATCH_ROW1_BOTTOM (SWATCH_ROW1_TOP + SWATCH_H)
#define SWATCH_ROW2_TOP 95
#define SWATCH_ROW2_BOTTOM (SWATCH_ROW2_TOP + SWATCH_H)
#define SWATCH_COL1_LEFT 30
#define SWATCH_COL1_RIGHT (SWATCH_COL1_LEFT + SWATCH_W)
#define SWATCH_COL2_LEFT 95
#define SWATCH_COL2_RIGHT (SWATCH_COL2_LEFT + SWATCH_W)
#define SWATCH_COL3_LEFT 160
#define SWATCH_COL3_RIGHT (SWATCH_COL3_LEFT + SWATCH_W)

#define POS_OP2_ALPHA_X 30
#define POS_OP2_ALPHA_Y 165

/* Test Operations Display Offsets on LCD (Full 1024x600 Layout without Banners) */
#define POS_OP3_BLIT_X 250
#define POS_OP3_BLIT_Y 55

#define POS_OP4_CSC_X 345
#define POS_OP4_CSC_Y 25
#define POS_OP4_RGB565_X 345
#define POS_OP4_RGB565_Y 145

#define POS_OP5_STRETCH_X 740
#define POS_OP5_STRETCH_Y 25
#define OP5_SCALE_W 128
#define OP5_SCALE_H 128

#define POS_OP6_ROTATE_ROW1_Y 255
#define POS_OP6_ROTATE_ROW2_Y 325
#define POS_OP6_ROT0_X 30
#define POS_OP6_ROT90_X 95
#define POS_OP6_ROT180_X 160
#define POS_OP6_ROT270_X 30
#define POS_OP6_FLIP_H_X 95
#define POS_OP6_FLIP_V_X 160
#define OP6_ROT_CARD_SIZE 56
#define POS_OP6_CROP1_X 35
#define POS_OP6_CROP1_Y 405
#define POS_OP6_CROP2_X 85
#define POS_OP6_CROP2_Y 405
#define POS_OP6_CLIP_X 140
#define POS_OP6_CLIP_Y 395

#define POS_OP7_BLEND_HEADER_X 250
#define POS_OP7_BLEND_HEADER_Y 195
#define POS_OP7_BLEND_ROW1_Y 220
#define POS_OP7_BLEND_ROW2_Y 280
#define POS_OP7_BLEND_ROW3_Y 340
#define POS_OP7_BLEND_ROW4_Y 400
#define POS_OP7_BLEND_COL1_X 250
#define POS_OP7_BLEND_COL2_X 308
#define POS_OP7_BLEND_COL3_X 366
#define POS_OP7_BLEND_COL4_X 424
#define OP7_BLEND_CARD_SIZE 42

#define COLOR_BLEND_SRC_MAGENTA_50 0x80FF00FFUL
#define COLOR_BLEND_DST_CYAN_100 0xFF00FFFFUL
#define COLOR_BLEND_SRC_PURPLE_PREMUL 0x80800080UL
#define COLOR_BLEND_SRC_RED_50 0x80FF0000UL
#define COLOR_BLEND_DST_BLUE_100 0xFF0000FFUL
#define COLOR_BLEND_LINEAR_ADD 0x40404040UL
#define COLOR_BLEND_SRC_WHITE_50 0x80FFFFFFUL
#define COLOR_BLEND_DST_RED_100 0xFFFF0000UL
#define COLOR_BLEND_SRC_MAGENTA_100 0xFFFF00FFUL
#define COLOR_BLEND_DST_WHITE_50 0x80FFFFFFUL
#define COLOR_BLEND_SRC_GREEN_50 0x8000FF00UL
#define COLOR_BLEND_SRC_ORANGE_50 0x80FF8000UL
#define COLOR_BLEND_DST_NAVY_100 0xFF000080UL

#define POS_OP8_GALPHA_ROW_Y 220
#define POS_OP8_BAR1_X 510
#define POS_OP8_BAR2_X 565
#define POS_OP8_BAR3_X 620
#define POS_OP8_BAR4_X 675
#define OP8_BAR_WIDTH 42
#define OP8_BAR_HEIGHT 65
#define OP8_ALPHA_VAL_25PCT 64
#define OP8_ALPHA_VAL_50PCT 128
#define OP8_ALPHA_VAL_75PCT 192
#define OP8_ALPHA_VAL_100PCT 255

#define POS_OP10_MULTI_BLT_X 520
#define POS_OP10_MULTI_BLT_Y 435
#define POS_OP10_ROT_BLT_X 595
#define POS_OP10_ROT_BLT_Y 435
#define OP10_NUM_LAYERS 3

#define POS_OP9_SRC_X 505
#define POS_OP9_NODITHER_X 580
#define POS_OP9_DITHER_X 655
#define POS_OP9_Y 315

#define POS_OP11_COPY_X 670
#define POS_OP11_COPY_Y 435

#define OP11_COPY_BUFFER_SIZE 1024
#define OP11_COPY_PATTERN_BYTE 0xCD

#define POS_OP16_LINE_X 830
#define POS_OP16_LINE_Y 215
#define OP16_LINE_CARD_SIZE 96

#define POS_OP17_COLORKEY_X 830
#define POS_OP17_COLORKEY_Y 335
#define OP17_COLORKEY_CARD_SIZE 96

#define POS_OP18_PATTERN_X 830
#define POS_OP18_PATTERN_Y 455
#define OP18_PATTERN_CARD_SIZE 96

#define POS_OP19_GLYPH_X 932
#define POS_OP19_GLYPH_Y 455
#define OP19_GLYPH_CARD_W 84
#define OP19_GLYPH_CARD_H 96

/* =========================================================================
 * 4. Golden CRC32 Standards for Strict Hardware Verification
 * ========================================================================= */
#define GOLDEN_CRC_OP2_CLEAR 0xE05939DFUL
#define GOLDEN_CRC_OP2_FILL_GLOBAL_ALPHA 0x8F51D608UL
#define GOLDEN_CRC_OP3_DIRECT_BLIT 0x1377A7EAUL
#define GOLDEN_CRC_OP4_YUYV 0x9D17B360UL
#define GOLDEN_CRC_OP4_YVYU 0x1A226233UL
#define GOLDEN_CRC_OP4_UYVY 0x9D17B360UL
#define GOLDEN_CRC_OP4_VYUY 0x1A226233UL
#define GOLDEN_CRC_OP4_NV12 0x1CADA66CUL
#define GOLDEN_CRC_OP4_NV21 0x1CADA66CUL
#define GOLDEN_CRC_OP4_I420 0x1CADA66CUL
#define GOLDEN_CRC_OP4_YV12 0x1CADA66CUL
#define GOLDEN_CRC_OP4_RGB565_ARGB8888 0x4E9C5077UL
#define GOLDEN_CRC_OP5_STRETCH_UP 0x68E6DABCUL
#define GOLDEN_CRC_OP5_STRETCH_DOWN 0xFCDF5426UL
#define GOLDEN_CRC_OP5_STRETCH_ARB 0xB7663DF4UL
#define GOLDEN_CRC_OP6_ROTATE90 0x57D0F093UL
#define GOLDEN_CRC_OP6_CROP32 0x32EE3BD4UL
#define GOLDEN_CRC_OP6_CLIP48 0x86DC7613UL
#define GOLDEN_CRC_OP8_GLOBAL_ALPHA 0x60CBC991UL
#define GOLDEN_CRC_OP9_DITHER_SRC 0x79D08BE4UL
#define GOLDEN_CRC_OP9_DITHER_NODITHER 0xE3F2770EUL
#define GOLDEN_CRC_OP9_DITHER_DITHERED 0x7115D190UL
#define GOLDEN_CRC_OP10_MULTI_BLT 0x9BF3DDF5UL
#define GOLDEN_CRC_OP10_VAR_BLOCK_64X64 0x936878D4UL
#define GOLDEN_CRC_OP10_MULTI_ROT90 0xFB3926C9UL
#define GOLDEN_CRC_OP13_SYNC_BLK 0x1377A7EAUL
#define GOLDEN_CRC_OP13_SYNC_ASYNC 0x1377A7EAUL
#define GOLDEN_CRC_OP13_PIPELINE 0x1377A7EAUL
#define GOLDEN_CRC_OP14_CACHE_CLEAN 0x80C309CEUL
#define GOLDEN_CRC_OP14_CACHE_FLUSH 0x8F315A84UL
#define GOLDEN_CRC_OP14_CACHE_INVAL 0x8F315A84UL
#define GOLDEN_CRC_OP16_LINE_DRAWING 0x3D8D036CUL
#define GOLDEN_CRC_OP17_COLORKEY 0xBCD77CADUL
#define GOLDEN_CRC_OP18_PATTERN 0xADD3E5B0UL
#define GOLDEN_CRC_OP19_GLYPH 0xBB0A7D27UL
#define GOLDEN_CRC_LCD_FULL_FRAMEBUFFER 0x3FE1A3A7UL

/* =========================================================================
 * 5. Helper Function Prototypes
 * ========================================================================= */
int gfx_demo_printf(const char *fmt, ...);
uint32_t calculate_crc32(const uint8_t *data, size_t length);
uint32_t gfx_get_directional_pattern_pixel(int x, int y, int w, int h);

int gfx_sample_clear(int dst_paddr, int width, int height, int rect_l, int rect_t, int rect_r, int rect_b,
                     uint32_t fill_color, enum gfx_format format);

int gfx_sample_clear2(int dst_paddr, int width, int height, int rect_l, int rect_t, int rect_r, int rect_b,
                      uint32_t fill_color, uint8_t global_alpha, enum gfx_format format);

int gfx_sample_direct_blit(int src_paddr, int dst_paddr, int src_w, int src_h, int dst_w, int dst_h, int dst_x,
                           int dst_y, enum gfx_format format);

int gfx_sample_blit_format(int src_paddr, enum gfx_format src_fmt, int src_w, int src_h, int dst_paddr,
                           enum gfx_format dst_fmt, int dst_w, int dst_h, int dst_x, int dst_y);

int gfx_sample_csc(int y_paddr, int u_paddr, int v_paddr, int dst_paddr, int yuv_w, int yuv_h, int dst_w, int dst_h,
                   int dst_x, int dst_y, enum gfx_format yuv_fmt, enum gfx_format rgb_fmt);

int gfx_sample_stretch_blit(int src_paddr, int dst_paddr, int src_w, int src_h, int dst_w, int dst_h, int dst_x,
                            int dst_y, int scale_w, int scale_h, enum gfx_format format);

int gfx_sample_crop_and_rotate(int src_paddr, int dst_paddr, int crop_x, int crop_y, int crop_w, int crop_h, int src_w,
                               int src_h, int dst_w, int dst_h, int dst_x, int dst_y, int out_w, int out_h,
                               enum gfx_rotation rot, enum gfx_format format);

int gfx_sample_alpha_blend(int src_paddr, int dst_paddr, int src_w, int src_h, int dst_w, int dst_h, int dst_x,
                           int dst_y, enum gfx_blend_func src_blend, enum gfx_blend_func dst_blend);

int gfx_sample_global_alpha(int src_paddr, int dst_paddr, int src_w, int src_h, int dst_w, int dst_h, int dst_x,
                            int dst_y, uint8_t global_alpha);

int gfx_sample_dither(int src_paddr, int dst_paddr, int width, int height);

int gfx_sample_multi_layer_blit(int *src_paddrs, int dst_paddr, int num_layers, int width, int height, int dst_x,
                                int dst_y);

int gfx_sample_multi_layer_blit_ex(int *src_paddrs, int dst_paddr, int num_layers, int width, int height, int dst_x,
                                   int dst_y, const gfx_multi_blt_cfg_t *cfg, const enum gfx_rotation *src_rots,
                                   enum gfx_rotation dst_rot);

int gfx_sample_fast_copy(struct gfx_buf *dst_buf, struct gfx_buf *src_buf, int size_bytes);

/* =========================================================================
 * 6. Operator Test Runner Prototypes
 * ========================================================================= */
void gfx_run_sample_step0_banners(void);
int gfx_run_sample_op1_feature_query(void);
int gfx_run_sample_op2_clear(void);
int gfx_run_sample_op3_direct_blit(gfx_buf_t *buf_src);
int gfx_run_sample_op4_csc(void);
int gfx_run_sample_op5_stretch_blit(gfx_buf_t *buf_src);
int gfx_run_sample_op6_crop_rotate(gfx_buf_t *buf_src);
int gfx_run_sample_op7_all_blend_modes(void);
int gfx_run_sample_op8_global_alpha(gfx_buf_t *buf_src);
int gfx_run_sample_op9_dither(gfx_buf_t *buf_src);
int gfx_run_sample_op10_multi_blt(void);
int gfx_run_sample_op11_fast_copy(gfx_buf_t *buf_src);
int gfx_run_sample_op12_interrupt_test(void);
int gfx_run_sample_op13_sync_async_pipeline(gfx_buf_t *buf_src);
int gfx_run_sample_op14_cache_op(void);
int gfx_run_sample_op15_alloc_free_orthogonal_test(void);
int gfx_run_sample_op16_line_drawing(void);
int gfx_run_sample_op17_colorkey(void);
int gfx_run_sample_op18_pattern(void);
int gfx_run_sample_op19_glyph(void);

void gfx_run_lcd_framebuffer_verify(int *p_fb_pass, int *p_fb_fail);

rt_err_t gfx_demo_fb_acquire(struct gfx_demo_fb_ctx *ctx);
void gfx_demo_fb_present(struct gfx_demo_fb_ctx *ctx);
void gfx_demo_fb_release(struct gfx_demo_fb_ctx *ctx);

int gfx_2dop_run(void);
int gfx_osal_run(rt_uint32_t rounds);
int gfx_osal_start_bg(void);
int gfx_osal_stop_bg(void);

#ifdef __cplusplus
}
#endif

#endif /* __GFX_SMPL_COMMON_H__ */
