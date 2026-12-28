/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NU_DHARA_H__
#define __NU_DHARA_H__

#include <rtthread.h>
#include <rtdevice.h>
#include "dhara_rt.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef NU_DHARA_MAX_DEVS
#define NU_DHARA_MAX_DEVS   6U
#endif

rt_err_t nu_dhara_register_mtd(const char *blk_name,
                               const char *mtd_name,
                               rt_uint8_t gc_ratio);

rt_err_t nu_dhara_register_mtd_range(const char *blk_name,
                                     const char *mtd_name,
                                     rt_uint32_t start_block,
                                     rt_uint32_t block_count,
                                     rt_uint8_t gc_ratio);

rt_err_t nu_dhara_unregister_blk(const char *blk_name);

struct dhara_rt_device *nu_dhara_find_by_blk(const char *blk_name);

const char *nu_dhara_get_mtd_name(const char *blk_name);

rt_err_t nu_dhara_mount_fatfs(const char *mtd_name,
                              const char *blk_name,
                              const char *mnt_path,
                              rt_bool_t auto_mkfs);

int nu_dhara_mnt_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __NU_DHARA_H__ */
