/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* --- Op 11: Hardware Buffer Fast Copy (gfx_memcpy) Multi-Case Test Suite &
 * Display to LCD --- */
int gfx_run_sample_op11_fast_copy(gfx_buf_t *buf_src)
{
    gfx_demo_printf("\r\n[Op 11] Hardware Buffer Block Copy (gfx_memcpy) Test Suite & "
                    "LCD Display @ x:%d, y:%d ...\r\n",
                    POS_OP11_COPY_X, POS_OP11_COPY_Y);
    int all_passed = 1;

    gfx_buf_t *s = gfx_alloc(GFX_ALIGN64(16384), 0);
    gfx_buf_t *d = gfx_alloc(GFX_ALIGN64(16384), 0);
    if (!s || !d)
    {
        if (d)
        {
            gfx_free(d);
        }
        if (s)
        {
            gfx_free(s);
        }
        gfx_demo_printf("[GFXTEST] case=op11_fast_copy result=FAIL detail=alloc_failed\r\n");
        return -1;
    }

    uint8_t *ps = (uint8_t *)s->buf_vaddr;
    uint8_t *pd = (uint8_t *)d->buf_vaddr;

    /* Test Case 1: Small unaligned size (17 bytes: 4 pixels + 1 byte remainder) */
    {
        const int test_sz = 17;
        for (int i = 0; i < test_sz; i++)
        {
            ps[i] = (uint8_t)(0xA0 + i);
        }
        memset(pd, 0, test_sz);
        gfx_cache_op(s, GFX_CACHE_CLEAN);
        gfx_cache_op(d, GFX_CACHE_FLUSH);

        int ret = gfx_sample_fast_copy(d, s, test_sz);
        gfx_cache_op(d, GFX_GLOBAL_INVALIDATE);
        int match = (memcmp(pd, ps, test_sz) == 0);
        uint32_t crc = calculate_crc32(pd, test_sz);
        gfx_demo_printf("  - Case 11.1 (Small Unaligned 17B) : %s (CRC32=0x%08X)\r\n",
                        (ret == 0 && match) ? "PASS" : "FAIL", (unsigned int)crc);
        if (ret != 0 || !match)
        {
            all_passed = 0;
        }
    }

    /* Test Case 2: Exact 1-Line boundary (1024 bytes: 256 pixels x 4B) */
    {
        const int test_sz = 1024;
        for (int i = 0; i < test_sz; i++)
        {
            ps[i] = (uint8_t)(i ^ 0x5A);
        }
        memset(pd, 0, test_sz);
        gfx_cache_op(s, GFX_CACHE_CLEAN);
        gfx_cache_op(d, GFX_CACHE_FLUSH);

        int ret = gfx_sample_fast_copy(d, s, test_sz);
        gfx_cache_op(d, GFX_GLOBAL_INVALIDATE);
        int match = (memcmp(pd, ps, test_sz) == 0);
        uint32_t crc = calculate_crc32(pd, test_sz);
        gfx_demo_printf("  - Case 11.2 (Exact 1024B Line)    : %s (CRC32=0x%08X)\r\n",
                        (ret == 0 && match) ? "PASS" : "FAIL", (unsigned int)crc);
        if (ret != 0 || !match)
        {
            all_passed = 0;
        }
    }

    /* Test Case 3: Medium unaligned size (1027 bytes: 1 line + 3 remainder bytes) */
    {
        const int test_sz = 1027;
        for (int i = 0; i < test_sz; i++)
        {
            ps[i] = (uint8_t)((i * 3 + 7) & 0xFF);
        }
        memset(pd, 0, test_sz);
        gfx_cache_op(s, GFX_CACHE_CLEAN);
        gfx_cache_op(d, GFX_CACHE_FLUSH);

        int ret = gfx_sample_fast_copy(d, s, test_sz);
        gfx_cache_op(d, GFX_GLOBAL_INVALIDATE);
        int match = (memcmp(pd, ps, test_sz) == 0);
        uint32_t crc = calculate_crc32(pd, test_sz);
        gfx_demo_printf("  - Case 11.3 (Unaligned 1027B)     : %s (CRC32=0x%08X)\r\n",
                        (ret == 0 && match) ? "PASS" : "FAIL", (unsigned int)crc);
        if (ret != 0 || !match)
        {
            all_passed = 0;
        }
    }

    /* Test Case 4: Arbitrary prime size (3571 bytes: multi-line + partial line + remainder) */
    {
        const int test_sz = 3571;
        for (int i = 0; i < test_sz; i++)
        {
            ps[i] = (uint8_t)((i ^ 0x3C) + (i >> 4));
        }
        memset(pd, 0, test_sz);
        gfx_cache_op(s, GFX_CACHE_CLEAN);
        gfx_cache_op(d, GFX_CACHE_FLUSH);

        int ret = gfx_sample_fast_copy(d, s, test_sz);
        gfx_cache_op(d, GFX_GLOBAL_INVALIDATE);
        int match = (memcmp(pd, ps, test_sz) == 0);
        uint32_t crc = calculate_crc32(pd, test_sz);
        gfx_demo_printf("  - Case 11.4 (Arbitrary 3571B)     : %s (CRC32=0x%08X)\r\n",
                        (ret == 0 && match) ? "PASS" : "FAIL", (unsigned int)crc);
        if (ret != 0 || !match)
        {
            all_passed = 0;
        }
    }

    /* Test Case 5: Large Block Copy (16384 bytes = 16 KB) */
    {
        const int test_sz = 16384;
        for (int i = 0; i < test_sz; i++)
        {
            ps[i] = (uint8_t)(i & 0xFF);
        }
        memset(pd, 0, test_sz);
        gfx_cache_op(s, GFX_CACHE_CLEAN);
        gfx_cache_op(d, GFX_CACHE_FLUSH);

        int ret = gfx_sample_fast_copy(d, s, test_sz);
        gfx_cache_op(d, GFX_GLOBAL_INVALIDATE);
        int match = (memcmp(pd, ps, test_sz) == 0);
        uint32_t crc = calculate_crc32(pd, test_sz);
        gfx_demo_printf("  - Case 11.5 (Large 16KB Block)    : %s (CRC32=0x%08X)\r\n",
                        (ret == 0 && match) ? "PASS" : "FAIL", (unsigned int)crc);
        if (ret != 0 || !match)
        {
            all_passed = 0;
        }
    }

    /* Test Case 6: Explicit Surface Staging & Negative Stride Rejection Suite */
    {
        void *h_dev = NULL;
        if ((gfx_open(&h_dev) == 0) && (h_dev != RT_NULL))
        {
            struct gfx_surface unaligned_src;
            memset(&unaligned_src, 0, sizeof(unaligned_src));
            unaligned_src.width = 14;
            unaligned_src.height = 14;
            unaligned_src.format = GFX_ARGB8888;
            unaligned_src.stride = 56; /* 14 * 4 = 56 B -> (56 & 0x0F) == 8 != 0 (UNALIGNED) */
            unaligned_src.planes[0] = s->buf_paddr;
            unaligned_src.rect.tl.x = 0;
            unaligned_src.rect.tl.y = 0;
            unaligned_src.rect.br.x = 14;
            unaligned_src.rect.br.y = 14;

            struct gfx_surface test_dst;
            memset(&test_dst, 0, sizeof(test_dst));
            test_dst.width = 32;
            test_dst.height = 32;
            test_dst.format = GFX_ARGB8888;
            test_dst.stride = 32 * 4; /* 128 B -> 16-byte aligned */
            test_dst.planes[0] = d->buf_paddr;
            test_dst.rect.tl.x = 0;
            test_dst.rect.tl.y = 0;
            test_dst.rect.br.x = 32;
            test_dst.rect.br.y = 32;

            /* 6a. Negative verification: direct blit MUST immediately return -1 */
            int neg_ret = gfx_blt(h_dev, &unaligned_src, &test_dst);
            int neg_pass = (neg_ret == -1);

            /* 6b. Explicit staging helper verification */
            struct gfx_surface staged_surf;
            uint32_t *raw_src_pixels = (uint32_t *)s->buf_vaddr;
            for (int i = 0; i < 14 * 14; i++)
            {
                raw_src_pixels[i] = 0xFF38BDF8UL; /* Sky Blue */
            }
            struct gfx_buf *staged_buf = gfx_surface_stage(&unaligned_src, raw_src_pixels, &staged_surf);
            int stage_pass = 0;
            if (staged_buf)
            {
                /* Verify staged surface geometry satisfies hardware DMA (16-byte aligned stride: 64B) */
                if (staged_surf.stride == 64 && (staged_surf.stride & 0x0F) == 0 && (staged_surf.planes[0] & 0x3F) == 0)
                {
                    int blt_ret = gfx_blt(h_dev, &staged_surf, &test_dst);
                    gfx_finish(h_dev);
                    if (blt_ret == 0)
                    {
                        stage_pass = 1;
                    }
                }
                gfx_surface_free_staging(staged_buf);
            }

            int case6_pass = neg_pass && stage_pass;
            gfx_demo_printf("  - Case 11.6 (Explicit Staging & Stride Rejection): %s (neg=%d, stage=%d)\r\n",
                            case6_pass ? "PASS" : "FAIL", neg_ret, stage_pass);
            if (!case6_pass)
            {
                all_passed = 0;
            }
            gfx_close(h_dev);
        }
        else
        {
            all_passed = 0;
        }
    }

    /* Render Op 11 visual copy tile to LCD panel @ (630, 435) */
    if (buf_src)
    {
        gfx_buf_t *tile_dst = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
        if (tile_dst)
        {
            gfx_sample_fast_copy(tile_dst, buf_src, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);
            gfx_sample_direct_blit(tile_dst->buf_paddr, LCD_FB_PADDR, SAMPLE_TILE_W, SAMPLE_TILE_H, LCD_WIDTH,
                                   LCD_HEIGHT, POS_OP11_COPY_X, POS_OP11_COPY_Y, GFX_ARGB8888);
            gfx_free(tile_dst);
        }
    }

    gfx_free(d);
    gfx_free(s);

    if (all_passed)
    {
        gfx_demo_printf("[GFXTEST] case=op11_fast_copy result=PASS "
                        "detail=all_5_cases_passed\r\n");
        return 0;
    }
    else
    {
        gfx_demo_printf("[GFXTEST] case=op11_fast_copy result=FAIL detail=mismatch\r\n");
        return -1;
    }
}
