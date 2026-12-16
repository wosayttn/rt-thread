/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __DRV_EMAC_H__
#define __DRV_EMAC_H__

#include <stdint.h>
#include "rtconfig.h"

typedef enum
{
    EMAC_START = -1,
#if defined(BSP_USING_EMAC0)
    EMAC0_IDX,
#endif
#if defined(BSP_USING_EMAC1)
    EMAC1_IDX,
#endif
    EMAC_CNT
} EMAC_IDX;

#define NIOCTL_PRIV_CMD              0x1000
#define NIOCTL_PRIV_CHANGE_MAC       (NIOCTL_PRIV_CMD+1)

int nu_emac_assign_mac_addr(EMAC_IDX evIdx, uint8_t *pu8MacAddr);

#endif /* __DRV_EMAC_H__ */

