/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * NOTE: DO NOT include this file on the header file.
 */

#ifndef DBG_TAG
#ifndef LOG_TAG
#define DBG_TAG                         "drv"
#else
#define DBG_TAG                         LOG_TAG
#endif /* LOG_TAG */
#endif /* DBG_TAG */

#ifndef DBG_LVL
#ifdef DRV_DEBUG
#define DBG_LVL                         DBG_LOG
#else
#define DBG_LVL                         DBG_INFO
#endif /* DRV_DEBUG */
#endif /* DBG_LVL */

#include <rtdbg.h>

