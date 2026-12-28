/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __DRV_CHERRYUSB_H__
#define __DRV_CHERRYUSB_H__

#include <rtthread.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

rt_err_t nu_cherryusb_usbd_stop(uint8_t busid);
void nu_cherryusb_usbd_mark_started(rt_bool_t started);
rt_err_t nu_cherryusb_usbd_restore_default(void);

#ifdef __cplusplus
}
#endif

#endif /* __DRV_CHERRYUSB_H__ */
