/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __DRV_FMINAND_H__
#define __DRV_FMINAND_H__

#include <rtthread.h>
#include <drivers/mtd_nand.h>

int rt_hw_mtd_fminand_init(void);
rt_err_t nu_fminand_erase_block_force(struct rt_mtd_nand_device *device, rt_uint32_t block);
rt_err_t nu_fminand_write_page_raw(struct rt_mtd_nand_device *device,
                                   rt_off_t page,
                                   const rt_uint8_t *data,
                                   rt_uint32_t data_len);

#endif /* __DRV_FMINAND_H__ */
