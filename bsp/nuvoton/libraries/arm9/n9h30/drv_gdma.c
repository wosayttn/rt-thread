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

#define GDMA_CTL_EN_BME_32BIT   0x00002003UL
#define GDMA_CTL_SOFTREQ        0x00010000UL
#define GDMA_INTCS_TC0EN        0x00000001UL
#define GDMA_INTCS_TC0F         0x00000100UL
#define GDMA_INTCS_CTL_MASK     0x000000FFUL
#define GDMA_BURST_UNIT_BYTES   32UL

static rt_sem_t s_gdma_sem = RT_NULL;
static rt_mutex_t s_gdma_lock = RT_NULL;
static rt_uint32_t s_pending_dst = 0;
static rt_uint32_t s_pending_dma_size = 0;
static rt_bool_t s_dma_active = RT_FALSE;

static void nu_gdma_isr(int vector, void *param)
{
    rt_uint32_t intcs = inpw(REG_GDMA_INTCS);

    RT_UNUSED(vector);
    RT_UNUSED(param);

    if (intcs & GDMA_INTCS_TC0F)
    {
        /* Preserve control bits [7:0] and W1C only TC0F */
        outpw(REG_GDMA_INTCS, (intcs & GDMA_INTCS_CTL_MASK) | GDMA_INTCS_TC0F);
        if (s_gdma_sem != RT_NULL)
        {
            rt_sem_release(s_gdma_sem);
        }
    }
}

void GDMA_M2M_Transfer(uint32_t u32DestAddr, uint32_t u32SrcAddr, uint32_t u32TransferSize)
{
    rt_uint32_t dma_bytes;
    rt_uint32_t rem_bytes;

    if ((s_gdma_sem == RT_NULL) || (s_gdma_lock == RT_NULL) || (u32TransferSize == 0UL))
    {
        return;
    }

    rt_mutex_take(s_gdma_lock, RT_WAITING_FOREVER);

    /* Ensure 32-byte alignment and at least one 32-byte burst; otherwise use CPU copy */
    if (((u32DestAddr & (GDMA_BURST_UNIT_BYTES - 1UL)) != 0UL) ||
        ((u32SrcAddr & (GDMA_BURST_UNIT_BYTES - 1UL)) != 0UL) ||
        (u32TransferSize < GDMA_BURST_UNIT_BYTES))
    {
        rt_memcpy((void *)(rt_ubase_t)u32DestAddr, (const void *)(rt_ubase_t)u32SrcAddr, u32TransferSize);
        s_dma_active = RT_FALSE;
        rt_sem_control(s_gdma_sem, RT_IPC_CMD_RESET, RT_NULL);
        rt_sem_release(s_gdma_sem);
        return;
    }

    dma_bytes = u32TransferSize & ~(GDMA_BURST_UNIT_BYTES - 1UL);
    rem_bytes = u32TransferSize - dma_bytes;
    if (rem_bytes > 0UL)
    {
        rt_memcpy((void *)(rt_ubase_t)(u32DestAddr + dma_bytes),
                  (const void *)(rt_ubase_t)(u32SrcAddr + dma_bytes),
                  rem_bytes);
    }

    rt_sem_control(s_gdma_sem, RT_IPC_CMD_RESET, RT_NULL);

    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, (void *)(rt_ubase_t)u32SrcAddr, (int)dma_bytes);
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)(rt_ubase_t)u32DestAddr, (int)dma_bytes);

    s_pending_dst = u32DestAddr;
    s_pending_dma_size = dma_bytes;
    s_dma_active = RT_TRUE;

    /* Disable/Reset GDMA Channel 0 */
    outpw(REG_GDMA_CTL0, 0UL);

    /* GDMA Channel 0 Source / Destination / Burst Count */
    outpw(REG_GDMA_SRCB0, u32SrcAddr);
    outpw(REG_GDMA_DSTB0, u32DestAddr);
    outpw(REG_GDMA_TCNT0, dma_bytes >> 5);

    /* Configure GDMAEN, BME, TWS=2 (32-bit burst) */
    outpw(REG_GDMA_CTL0, GDMA_CTL_EN_BME_32BIT);

    /* Enable Channel-0 interrupt (preserve control bits, avoid W1C on status bits) */
    outpw(REG_GDMA_INTCS, (inpw(REG_GDMA_INTCS) & GDMA_INTCS_CTL_MASK) | GDMA_INTCS_TC0EN);

    /* Trigger SoftReq on GDMA Channel 0 */
    outpw(REG_GDMA_CTL0, inpw(REG_GDMA_CTL0) | GDMA_CTL_SOFTREQ);
}

void GDMA_WaitForCompletion(void)
{
    if ((s_gdma_sem == RT_NULL) || (s_gdma_lock == RT_NULL))
    {
        return;
    }

    rt_sem_take(s_gdma_sem, RT_WAITING_FOREVER);

    if (s_dma_active)
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, (void *)(rt_ubase_t)s_pending_dst, (int)s_pending_dma_size);
        s_dma_active = RT_FALSE;
    }

    rt_mutex_release(s_gdma_lock);
}

static int rt_hw_gdma_init(void)
{
    s_gdma_sem = rt_sem_create("gdma_sem", 0, RT_IPC_FLAG_FIFO);
    if (s_gdma_sem == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    s_gdma_lock = rt_mutex_create("gdma_mtx", RT_IPC_FLAG_PRIO);
    if (s_gdma_lock == RT_NULL)
    {
        rt_sem_delete(s_gdma_sem);
        s_gdma_sem = RT_NULL;
        return -RT_ENOMEM;
    }

    /* Enable IP engine clock and reset */
    nu_sys_ipclk_enable(GDMACKEN);
    nu_sys_ip_reset(GDMARST);

    /* Install and enable interrupt service routine */
    rt_hw_interrupt_install(GDMA0_IRQn, nu_gdma_isr, RT_NULL, "gdma");
    rt_hw_interrupt_umask(GDMA0_IRQn);

    return RT_EOK;
}
INIT_BOARD_EXPORT(rt_hw_gdma_init);
