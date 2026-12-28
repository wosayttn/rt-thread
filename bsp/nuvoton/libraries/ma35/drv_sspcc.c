/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_SSPCC)

#include "NuMicro.h"
#include "drv_common.h"
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/

/* Static Variables ----------------------------------------------------------*/

/* Functions Implementation --------------------------------------------------*/
rt_err_t nu_sspcc_init(void)
{
    uint32_t i, j;

    /* Enable SSPCC clock. */
    CLK->APBCLK2 |= CLK_APBCLK2_SSPCCEN_Msk;

    /* Allow shared SYS and RTC register access across TrustZone domains. */
    SSPCC->SINFAEN |= (SSPCC_SINFAEN_SYSSIAEN_Msk | SSPCC_SINFAEN_RTCSIAEN_Msk);

    /* Assign all SRAM1 capacity to TZNS. */
    SSPCC->SRAMSB = 0;

    /* Set all GPIO security set to TZNS. */
    for (i = 0; i < 16; i++)
    {
        for (j = 0; j < 14; j++)
        {
            SSPCC_SetRealm_GPIO((uint32_t)((rt_ubase_t)GPIO_BASE + (j * 0x40U)), i, SSPCC_SSET_TZNS);
        }
    }

    return RT_EOK;
}

#endif /* defined(BSP_USING_SSPCC) */
