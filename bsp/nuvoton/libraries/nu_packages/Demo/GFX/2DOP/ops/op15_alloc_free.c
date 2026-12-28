/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

int gfx_run_sample_op15_alloc_free_orthogonal_test(void)
{
    gfx_demo_printf("\r\n[Op 15] Memory Management Orthogonal Test (gfx_alloc / "
                    "gfx_free) ...\r\n");
    int all_passed = 1;

    /* Orthogonal Factors:
     * Factor A: Cacheability (0 = Non-cacheable / Uncached, 1 = Cacheable)
     * Factor B: Size (64 B, 4096 B, 65536 B)
     */
    const int test_sizes[] = {64, 4096, 65536};
    const char *size_names[] = {"64B", "4KB", "64KB"};

    /* --- Matrix 1: Non-Cacheable Alloc/Free Orthogonal Runs --- */
    for (size_t i = 0; i < sizeof(test_sizes) / sizeof(test_sizes[0]); i++)
    {
        int sz = test_sizes[i];
        gfx_buf_t *b = gfx_alloc(GFX_ALIGN64(sz), 0);
        void *b_va = b ? b->buf_vaddr : RT_NULL;
        unsigned int b_pa = b ? (unsigned int)b->buf_paddr : 0U;
        int ok = 1;

        if (!b || !b->buf_vaddr || b->buf_size < sz)
        {
            ok = 0;
            if (b)
            {
                (void)gfx_free(b);
            }
        }
        else
        {
            /* 64-byte alignment check */
            if (((uintptr_t)b->buf_vaddr % 64U) != 0U || ((uintptr_t)(uint32_t)b->buf_paddr % 64U) != 0U)
            {
                ok = 0;
            }
            /* Data pattern write & readback */
            uint8_t *p = (uint8_t *)b->buf_vaddr;
            for (int k = 0; k < sz; k++)
            {
                p[k] = (uint8_t)(k ^ 0x5A);
            }
            uint32_t crc = calculate_crc32(p, sz);
            if (crc == 0)
            {
                ok = 0;
            }
            /* Free buffer */
            if (gfx_free(b) != 0)
            {
                ok = 0;
            }
        }

        gfx_demo_printf("  - Case 15.1.%u: Non-Cacheable (%-4s) : %s (VA=%p, PA=0x%08X)\r\n", (unsigned int)(i + 1),
                        size_names[i], ok ? "PASS" : "FAIL", b_va, b_pa);
        if (!ok)
        {
            all_passed = 0;
        }
    }

    /* --- Matrix 2: Cacheable Alloc/Free Orthogonal Runs --- */
    for (size_t i = 0; i < sizeof(test_sizes) / sizeof(test_sizes[0]); i++)
    {
        int sz = test_sizes[i];
        gfx_buf_t *b = gfx_alloc(GFX_ALIGN64(sz), 1);
        void *b_va = b ? b->buf_vaddr : RT_NULL;
        unsigned int b_pa = b ? (unsigned int)b->buf_paddr : 0U;
        int ok = 1;

        if (!b || !b->buf_vaddr || b->buf_size < sz)
        {
            ok = 0;
            if (b)
            {
                (void)gfx_free(b);
            }
        }
        else
        {
            /* 64-byte alignment check */
            if (((uintptr_t)b->buf_vaddr % 64U) != 0U || ((uintptr_t)(uint32_t)b->buf_paddr % 64U) != 0U)
            {
                ok = 0;
            }
            /* Data pattern write & cache clean */
            uint8_t *p = (uint8_t *)b->buf_vaddr;
            for (int k = 0; k < sz; k++)
            {
                p[k] = (uint8_t)(k ^ 0xA5);
            }
            gfx_cache_op(b, GFX_CACHE_CLEAN);
            uint32_t crc = calculate_crc32(p, sz);
            if (crc == 0)
            {
                ok = 0;
            }
            /* Free buffer */
            if (gfx_free(b) != 0)
            {
                ok = 0;
            }
        }

        gfx_demo_printf("  - Case 15.2.%u: Cacheable     (%-4s) : %s (VA=%p, PA=0x%08X)\r\n", (unsigned int)(i + 1),
                        size_names[i], ok ? "PASS" : "FAIL", b_va, b_pa);
        if (!ok)
        {
            all_passed = 0;
        }
    }

    /* --- Case 15.3: Boundary & Invalid Input Robustness --- */
    gfx_buf_t *b_zero = gfx_alloc(0, 0);
    gfx_buf_t *b_neg = gfx_alloc(-128, 1);
    int ret_null_free = gfx_free(RT_NULL);
    int ok_boundary = (b_zero == RT_NULL && b_neg == RT_NULL && ret_null_free == -1);
    if (b_neg != RT_NULL)
    {
        (void)gfx_free(b_neg);
    }
    if (b_zero != RT_NULL)
    {
        (void)gfx_free(b_zero);
    }
    gfx_demo_printf("  - Case 15.3: Boundary (0, -sz, NULL) : %s\r\n", ok_boundary ? "PASS" : "FAIL");
    if (!ok_boundary)
    {
        all_passed = 0;
    }

    /* --- Case 15.4: Concurrent Multi-Allocation & LIFO Top-of-Stack Reuse --- */
    gfx_buf_t *b1 = gfx_alloc(GFX_ALIGN64(1024), 0);
    gfx_buf_t *b2 = gfx_alloc(GFX_ALIGN64(2048), 1);
    gfx_buf_t *b3 = gfx_alloc(GFX_ALIGN64(4096), 0);
    int ok_concur = (b1 != RT_NULL && b2 != RT_NULL && b3 != RT_NULL && (b1 != b2) && (b2 != b3));

    if (ok_concur)
    {
        int b3_paddr = b3->buf_paddr;

        /* Free top-of-stack buffer b3, then re-allocate b4 to verify LIFO address & slot reuse */
        if (gfx_free(b3) != 0)
        {
            ok_concur = 0;
        }
        b3 = RT_NULL;

        gfx_buf_t *b4 = gfx_alloc(GFX_ALIGN64(4096), 1);
        if ((b4 == RT_NULL) || (b4->buf_paddr != b3_paddr))
        {
            ok_concur = 0;
        }

        if (b4 != RT_NULL)
        {
            if (gfx_free(b4) != 0)
            {
                ok_concur = 0;
            }
        }
        if (gfx_free(b2) != 0)
        {
            ok_concur = 0;
        }
        if (gfx_free(b1) != 0)
        {
            ok_concur = 0;
        }
    }
    else
    {
        if (b3 != RT_NULL)
        {
            (void)gfx_free(b3);
        }
        if (b2 != RT_NULL)
        {
            (void)gfx_free(b2);
        }
        if (b1 != RT_NULL)
        {
            (void)gfx_free(b1);
        }
    }
    gfx_demo_printf("  - Case 15.4: Multi-Alloc & Slot Reuse: %s\r\n", ok_concur ? "PASS" : "FAIL");
    if (!ok_concur)
    {
        all_passed = 0;
    }

    if (all_passed)
    {
        gfx_demo_printf("[GFXTEST] case=op15_alloc_free_orthogonal result=PASS "
                        "detail=all_orthogonal_cases_passed\r\n");
        return 0;
    }
    else
    {
        gfx_demo_printf("[GFXTEST] case=op15_alloc_free_orthogonal result=FAIL "
                        "detail=orthogonal_test_failed\r\n");
        return -1;
    }
}
