/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __DRV_WHC_H__
#define __DRV_WHC_H__

#include "drv_common.h"

typedef struct
{
    uint32_t content[WHC_BUFFER_LEN];
} nu_whc_msg;
typedef nu_whc_msg *nu_whc_msg_t;

#endif /* __DRV_WHC_H__ */
