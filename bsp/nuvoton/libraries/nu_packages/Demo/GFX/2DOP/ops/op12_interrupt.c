/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

int gfx_run_sample_op12_interrupt_test(void)
{
    struct nu_gfx_irq_stat stat;
    gfx_buf_t *test_buf;
    int ret;

    gfx_demo_printf("\r\n[Op 12] Hardware Interrupt Verification (GFX_IRQn = %d) ...\r\n", (int)GFX_IRQn);

    if (nu_gfx_reset_irq_stat() != RT_EOK)
    {
        gfx_demo_printf("[GFXTEST] case=op12_interrupt result=FAIL detail=drv_not_init\r\n");
        return -1;
    }
    (void)nu_gfx_drain_gpu_idle();

    test_buf = gfx_alloc(GFX_ALIGN64(SAMPLE_TILE_W * SAMPLE_TILE_H * 4), 0);
    if (test_buf == RT_NULL)
    {
        gfx_demo_printf("[GFXTEST] case=op12_interrupt result=FAIL detail=alloc_failed\r\n");
        return -1;
    }

    ret = gfx_sample_clear(test_buf->buf_paddr, SAMPLE_TILE_W, SAMPLE_TILE_H, 0, 0, SAMPLE_TILE_W, SAMPLE_TILE_H,
                           0x12345678, GFX_ARGB8888);

    rt_memset(&stat, 0, sizeof(stat));
    if ((nu_gfx_get_irq_stat(&stat) == RT_EOK) && (stat.irq_count == 0U))
    {
        (void)nu_gfx_wait_gpu_idle(50U);
        (void)nu_gfx_get_irq_stat(&stat);
    }

    (void)gfx_free(test_buf);

    if ((ret == 0) && (stat.irq_count > 0U))
    {
        gfx_demo_printf("  - GFX IRQ Handler Triggered! Total Count = %u, Last IntrVec = 0x%08X\r\n",
                        (unsigned int)stat.irq_count, (unsigned int)stat.last_intr_ack);
        gfx_demo_printf("[GFXTEST] case=op12_interrupt result=PASS detail=irq_count=%u,vec=0x%08X\r\n",
                        (unsigned int)stat.irq_count, (unsigned int)stat.last_intr_ack);
        return 0;
    }

    gfx_demo_printf("  - GFX IRQ Not Triggered (Count = %u, ret = %d)\r\n", (unsigned int)stat.irq_count, ret);
    gfx_demo_printf("[GFXTEST] case=op12_interrupt result=FAIL detail=count=%u\r\n", (unsigned int)stat.irq_count);
    return -1;
}
