/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"
#include <drv_ebi.h>
#include <rthw.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.ebi"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* Private variables ------------------------------------------------------------*/
static uint8_t nu_ebi_bank_mask = 0;

/* Public functions -------------------------------------------------------------*/
rt_err_t nu_ebi_init(uint32_t u32Bank, uint32_t u32DataWidth, uint32_t u32TimingClass, uint32_t u32BusMode, uint32_t u32CSActiveLevel)
{
    rt_base_t level;

    if (u32Bank > MAX_BANK)
    {
        return -RT_EINVAL;
    }

    level = rt_hw_interrupt_disable();
    /* Check this bank is not used */
    if ((1U << u32Bank) & nu_ebi_bank_mask)
    {
        rt_hw_interrupt_enable(level);
        return -RT_EBUSY;
    }

    if (!nu_ebi_bank_mask)
    {
        nu_sys_ipclk_enable(EBICKEN);
        nu_sys_ip_reset(EBIRST);
    }

    /* Initialize EBI */
    EBI_Open(u32Bank, u32DataWidth, u32TimingClass, u32BusMode, u32CSActiveLevel);

    nu_ebi_bank_mask |= (uint8_t)(1U << u32Bank);
    rt_hw_interrupt_enable(level);

    return RT_EOK;
}

rt_err_t nu_ebi_deinit(uint32_t u32Bank)
{
    rt_base_t level;

    if (u32Bank > MAX_BANK)
    {
        return -RT_EINVAL;
    }

    level = rt_hw_interrupt_disable();
    if (!((1U << u32Bank) & nu_ebi_bank_mask))
    {
        rt_hw_interrupt_enable(level);
        return -RT_EINVAL;
    }

    EBI_Close(u32Bank);
    nu_ebi_bank_mask &= (uint8_t)~(1U << u32Bank);
    if (!nu_ebi_bank_mask)
    {
        nu_sys_ipclk_disable(EBICKEN);
    }
    rt_hw_interrupt_enable(level);

    return RT_EOK;
}
