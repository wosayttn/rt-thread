/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

int gfx_run_sample_op14_cache_op(void)
{
    gfx_demo_printf("\r\n[Op 14] CPU Cache Maintenance (gfx_cache_op) ...\r\n");
    const int buf_sz = 4096;
    int all_passed = 1;

    /* 1. Allocate cacheable buffer (cacheable = 1) */
    gfx_buf_t *cbuf = gfx_alloc(GFX_ALIGN64(buf_sz), 1);
    if (!cbuf)
    {
        gfx_demo_printf("[GFXTEST] case=op14_cache_op result=FAIL detail=alloc_failed\r\n");
        return -1;
    }

    gfx_demo_printf("  - Buffer Allocated: VA=%p, PA=0x%08X (size=%d, cacheable=%d)\r\n", cbuf->buf_vaddr,
                    (unsigned int)cbuf->buf_paddr, buf_sz, 1);

    uint8_t *va = (uint8_t *)cbuf->buf_vaddr;

    /* Case 14.1: GFX_CACHE_CLEAN (Write-back dirty lines to DDR before GPU read) */
    for (int i = 0; i < buf_sz; i++)
    {
        va[i] = (uint8_t)(i ^ 0x37);
    }
    int ret_clean = gfx_cache_op(cbuf, GFX_CACHE_CLEAN);
    uint32_t crc_clean = calculate_crc32(va, buf_sz);
    int pass_clean = (ret_clean == 0 && crc_clean == GOLDEN_CRC_OP14_CACHE_CLEAN);
    gfx_demo_printf("  - Case 14.1: GFX_CACHE_CLEAN        : %s (CRC32=0x%08X)\r\n", pass_clean ? "PASS" : "FAIL",
                    (unsigned int)crc_clean);
    if (!pass_clean)
    {
        all_passed = 0;
    }

    /* Case 14.2: GFX_CACHE_FLUSH (Clean and Invalidate cache lines) */
    for (int i = 0; i < buf_sz; i++)
    {
        va[i] = (uint8_t)(i ^ 0x89);
    }
    int ret_flush = gfx_cache_op(cbuf, GFX_CACHE_FLUSH);
    uint32_t crc_flush = calculate_crc32(va, buf_sz);
    int pass_flush = (ret_flush == 0 && crc_flush == GOLDEN_CRC_OP14_CACHE_FLUSH);
    gfx_demo_printf("  - Case 14.2: GFX_CACHE_FLUSH        : %s (CRC32=0x%08X)\r\n", pass_flush ? "PASS" : "FAIL",
                    (unsigned int)crc_flush);
    if (!pass_flush)
    {
        all_passed = 0;
    }

    /* Case 14.3: GFX_GLOBAL_INVALIDATE (Invalidate cache lines before CPU read) */
    int ret_inval = gfx_cache_op(cbuf, GFX_GLOBAL_INVALIDATE);
    uint32_t crc_inval = calculate_crc32(va, buf_sz);
    int pass_inval = (ret_inval == 0 && crc_inval == GOLDEN_CRC_OP14_CACHE_INVAL);
    gfx_demo_printf("  - Case 14.3: GFX_GLOBAL_INVALIDATE  : %s (CRC32=0x%08X)\r\n", pass_inval ? "PASS" : "FAIL",
                    (unsigned int)crc_inval);
    if (!pass_inval)
    {
        all_passed = 0;
    }

    gfx_free(cbuf);

    if (all_passed)
    {
        gfx_demo_printf("[GFXTEST] case=op14_cache_op result=PASS "
                        "detail=all_3_modes_passed\r\n");
        return 0;
    }
    else
    {
        gfx_demo_printf("[GFXTEST] case=op14_cache_op result=FAIL detail=cache_op_failed\r\n");
        return -1;
    }
}
