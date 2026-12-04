/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(BSP_USING_LPSRAM) && defined(RT_USING_MEMHEAP)

#include "NuMicro.h"
#include "drv_lpsram.h"
#include <rthw.h>
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#define LPSRAM_MEMHEAP_NAME     "lpsram"
#define LPSRAM_MEMHEAP_SIZE     (8 * 1024)
#define LPSRAM_MEMHEAP_BEGIN    (LPSRAM_BASE)

/* Static Variables ----------------------------------------------------------*/
static struct rt_memheap s_lpmemheap;

/* Functions Implementation --------------------------------------------------*/
struct rt_memheap *nu_get_lpmemheap(void)
{
    return &s_lpmemheap;
}

int rt_hw_lpsram_init(void)
{
    return rt_memheap_init(&s_lpmemheap, LPSRAM_MEMHEAP_NAME, (void *)LPSRAM_MEMHEAP_BEGIN, LPSRAM_MEMHEAP_SIZE);
}
INIT_BOARD_EXPORT(rt_hw_lpsram_init);

#endif /* BSP_USING_LPSRAM && RT_USING_MEMHEAP */
