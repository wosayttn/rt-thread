/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NM_OSAL_RTT_H__
#define __NM_OSAL_RTT_H__

#include <rtthread.h>
#include "NVTMedia_OSAL.h"

#ifdef __cplusplus
extern "C" {
#endif

rt_err_t nm_osal_rtt_init(void);
const struct nm_osal_ops *nm_osal_rtt_get_ops(void);

#ifdef __cplusplus
}
#endif

#endif /* __NM_OSAL_RTT_H__ */
