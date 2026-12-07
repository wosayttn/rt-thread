/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.gdma"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

static rt_sem_t s_xGDMASem = RT_NULL;

static void nu_gdma_isr(int vector, void *param)
{
    if (inpw(REG_GDMA_INTCS) & 0x100)
    {
        outpw(REG_GDMA_INTCS, 0x100);
        if (s_xGDMASem)
            rt_sem_release(s_xGDMASem);
    }
}

void GDMA_M2M_Transfer(uint32_t u32DestAddr, uint32_t u32SrcAddr, uint32_t u32TransferSize)
{
    if (s_xGDMASem)
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, (void *)u32SrcAddr, (int)(u32TransferSize));

        /* Disable/Reset GDMA Channel 0 */
        outpw(REG_GDMA_CTL0,  0);

        /* GDMA Channel 0 Source Base Address Register */
        outpw(REG_GDMA_SRCB0, (uint32_t)u32SrcAddr);

        /* GDMA Channel 0 Destination Base Address Register */
        outpw(REG_GDMA_DSTB0, (uint32_t)u32DestAddr);

        /* GDMA Channel 0 Transfer byte count */
        outpw(REG_GDMA_TCNT0, u32TransferSize >> 5);

        /* Configurae GDMAEN, BME, TWS=2, Data-width=32.*/
        outpw(REG_GDMA_CTL0, 0x2003);

        /* Enable Channel-0 interrupt .*/
        outpw(REG_GDMA_INTCS, inpw(REG_GDMA_INTCS) | 0x1);

        /* SoftReq field of GDMA Channel 0.*/
        outpw(REG_GDMA_CTL0, inpw(REG_GDMA_CTL0) | 0x10000);
    }
}

void GDMA_WaitForCompletion(void)
{
    /* Wait it done */
    if (s_xGDMASem)
        rt_sem_take(s_xGDMASem, RT_WAITING_FOREVER);
}

static int rt_hw_gdma_init(void)
{
    s_xGDMASem = rt_sem_create("gdma_sem", 0, RT_IPC_FLAG_FIFO);
    RT_ASSERT(s_xGDMASem);

    /* Enable IP engine clock */
    nu_sys_ipclk_enable(GDMACKEN);

    /* Reset IP engine */
    nu_sys_ip_reset(GDMARST);

    /* GDMA engine clock */
    outpw(REG_CLK_HCLKEN, inpw(REG_CLK_HCLKEN) | 0x00001000);

    /* Install interrupt service routine */
    rt_hw_interrupt_install(GDMA0_IRQn, nu_gdma_isr, NULL, "gdma");

    /* Enable interrupt */
    rt_hw_interrupt_umask(GDMA0_IRQn);

    return 0;
}
INIT_BOARD_EXPORT(rt_hw_gdma_init);
