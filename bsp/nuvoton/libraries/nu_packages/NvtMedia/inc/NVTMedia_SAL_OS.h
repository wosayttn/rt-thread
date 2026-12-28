/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NUMEDIA_SAL_OS_H__
#define __NUMEDIA_SAL_OS_H__

#include <string.h>
#include "NVTMedia_OSAL.h"

#define nv_malloc(nbyte)         nm_malloc((size_t)(nbyte))
#define nv_free(addr)            nm_free((addr))
#define nv_memset(addr, nbyte)   memset((addr), 0, (size_t)(nbyte))
#define nv_align(n, a)           NM_ALIGN((n), (a))

#endif /* __NUMEDIA_SAL_OS_H__ */
