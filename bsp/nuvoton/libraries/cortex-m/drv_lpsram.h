/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __DRV_LPSRAM_H__
#define __DRV_LPSRAM_H__

#include <rtconfig.h>

#if defined(RT_USING_MEMHEAP)
#include <rthw.h>

struct rt_memheap *nu_get_lpmemheap(void);
#endif /* RT_USING_MEMHEAP */

#endif /* __DRV_LPSRAM_H__ */
