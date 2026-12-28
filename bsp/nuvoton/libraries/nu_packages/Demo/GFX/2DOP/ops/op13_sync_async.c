/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

/* Helper 1: Synchronous Blocking Blit Sample */
static int gfx_sample_blocking_blit(int src_paddr, int dst_paddr, int w, int h)
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&src, 0, sizeof(src));
    src.planes[0] = src_paddr;
    src.width = w;
    src.height = h;
    src.stride = w * 4;
    src.format = GFX_ARGB8888;
    src.rot = GFX_ROTATION_0;
    src.rect.tl.x = 0;
    src.rect.tl.y = 0;
    src.rect.br.x = w;
    src.rect.br.y = h;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = w;
    dst.height = h;
    dst.stride = w * 4;
    dst.format = GFX_ARGB8888;
    dst.rot = GFX_ROTATION_0;
    dst.rect.tl.x = 0;
    dst.rect.tl.y = 0;
    dst.rect.br.x = w;
    dst.rect.br.y = h;

    /* 1. Send Blit Command */
    ret = gfx_blt(handle, &src, &dst);

    /* 2. Blocking Synchronization: Wait for GPU FE and 2D Engine to complete */
    gfx_finish(handle);

    gfx_close(handle);
    return ret;
}

/* Helper 2: Asynchronous Non-Blocking Pipelined Blit Sample */
static int gfx_sample_nonblocking_blit(int src_paddr, int dst_paddr, int w, int h, void (*cpu_parallel_task)(void))
{
    void *handle = NULL;
    gfx_surface_t src, dst;
    int ret;

    if ((gfx_open(&handle) != 0) || (handle == RT_NULL))
    {
        return -1;
    }

    memset(&src, 0, sizeof(src));
    src.planes[0] = src_paddr;
    src.width = w;
    src.height = h;
    src.stride = w * 4;
    src.format = GFX_ARGB8888;
    src.rot = GFX_ROTATION_0;
    src.rect.tl.x = 0;
    src.rect.tl.y = 0;
    src.rect.br.x = w;
    src.rect.br.y = h;

    memset(&dst, 0, sizeof(dst));
    dst.planes[0] = dst_paddr;
    dst.width = w;
    dst.height = h;
    dst.stride = w * 4;
    dst.format = GFX_ARGB8888;
    dst.rot = GFX_ROTATION_0;
    dst.rect.tl.x = 0;
    dst.rect.tl.y = 0;
    dst.rect.br.x = w;
    dst.rect.br.y = h;

    /* 1. Queue Blit Command */
    ret = gfx_blt(handle, &src, &dst);

    /* 2. Non-blocking Flush: Start GPU FE DMA and return immediately (< 1us) */
    gfx_flush(handle);

    /* 3. CPU executes heavy parallel work while GPU renders in background */
    if (cpu_parallel_task)
    {
        cpu_parallel_task();
    }

    /* 4. Synchronization Barrier: Ensure GPU has finished before reading/flipping */
    gfx_finish(handle);

    gfx_close(handle);
    return ret;
}

static volatile uint32_t s_cpu_work_counter = 0;
static void sample_cpu_heavy_workload(void)
{
    /* Simulate CPU parallel work (e.g., audio decode, physics, game logic) */
    s_cpu_work_counter = 0;
    for (volatile int i = 0; i < 20000; i++)
    {
        s_cpu_work_counter += (uint32_t)(i ^ 0x5A);
    }
}

int gfx_run_sample_op13_sync_async_pipeline(gfx_buf_t *buf_src)
{
    gfx_demo_printf("\r\n[Op 13] Pipeline Synchronization (Blocking vs Non-blocking "
                    "Demo) ...\r\n");
    if (!buf_src)
    {
        return -1;
    }

    int all_passed = 1;
    gfx_buf_t *buf_blk_dst = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
    gfx_buf_t *buf_async_dst = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
    if (!buf_blk_dst || !buf_async_dst)
    {
        if (buf_async_dst)
        {
            gfx_free(buf_async_dst);
        }
        if (buf_blk_dst)
        {
            gfx_free(buf_blk_dst);
        }
        return -1;
    }

    gfx_sample_clear(buf_blk_dst->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H,
                     0x00000000, GFX_ARGB8888);
    gfx_sample_clear(buf_async_dst->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H,
                     0x00000000, GFX_ARGB8888);

    /* Test 1: Synchronous Blocking (gfx_finish) */
    int ret_blk = gfx_sample_blocking_blit(buf_src->buf_paddr, buf_blk_dst->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H);
    gfx_cache_op(buf_blk_dst, GFX_GLOBAL_INVALIDATE);
    uint32_t crc_blk = calculate_crc32((const uint8_t *)buf_blk_dst->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);
    int match_blk = (memcmp(buf_blk_dst->buf_vaddr, buf_src->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4) == 0);
    int pass_blk = (ret_blk == 0 && match_blk && crc_blk == GOLDEN_CRC_OP13_SYNC_BLK);
    gfx_demo_printf("  - Case 13.1: Blocking Mode (gfx_finish)    : %s (CRC32=0x%08X)\r\n", pass_blk ? "PASS" : "FAIL",
                    (unsigned int)crc_blk);
    if (!pass_blk)
    {
        all_passed = 0;
    }

    /* Test 2: Asynchronous Non-blocking (gfx_flush + CPU Parallel Task + gfx_finish) */
    int ret_async = gfx_sample_nonblocking_blit(buf_src->buf_paddr, buf_async_dst->buf_paddr, SAMPLE_TILE_W,
                                                SAMPLE_TILE_H, sample_cpu_heavy_workload);
    gfx_cache_op(buf_async_dst, GFX_GLOBAL_INVALIDATE);
    uint32_t crc_async = calculate_crc32((const uint8_t *)buf_async_dst->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4);
    int match_async = (memcmp(buf_async_dst->buf_vaddr, buf_src->buf_vaddr, SAMPLE_TILE_W * SAMPLE_TILE_H * 4) == 0);
    int pass_async = (ret_async == 0 && match_async && crc_async == GOLDEN_CRC_OP13_SYNC_ASYNC);
    gfx_demo_printf("  - Case 13.2: Non-blocking (gfx_flush+CPU)  : %s (CRC32=0x%08X, "
                    "CPU_Work=%u)\r\n",
                    pass_async ? "PASS" : "FAIL", (unsigned int)crc_async, (unsigned int)s_cpu_work_counter);
    if (!pass_async)
    {
        all_passed = 0;
    }

    gfx_free(buf_async_dst);
    gfx_free(buf_blk_dst);

    if (all_passed)
    {
        gfx_demo_printf("[GFXTEST] case=op13_sync_async result=PASS "
                        "detail=blk_crc=0x%08X,async_crc=0x%08X\r\n",
                        (unsigned int)crc_blk, (unsigned int)crc_async);
        return 0;
    }
    else
    {
        gfx_demo_printf("[GFXTEST] case=op13_sync_async result=FAIL detail=mismatch\r\n");
        return -1;
    }
}
