/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __BOARD_H__
#define __BOARD_H__

#include "NuMicro.h"
#include "drv_sys.h"

#if defined(__ARMCC_VERSION)
extern int Image$$RW_RAM1$$ZI$$Limit;
#define BOARD_HEAP_START (void *)&Image$$RW_RAM1$$ZI$$Limit
#elif defined(__GNUC__)
extern int __bss_end;
#define BOARD_HEAP_START ((void *)&__bss_end)
#else
#error "Unsupported toolchain"
#endif

#define BOARD_SDRAM_START 0x00000000
#if defined(BOARD_USING_NUC980G2)
#define BOARD_SDRAM_SIZE 0x08000000
#else
#define BOARD_SDRAM_SIZE 0x04000000
#endif
#define BOARD_SDRAM_NCNB_SIZE 0x00100000
#define BOARD_HEAP_END        ((void *)(BOARD_SDRAM_SIZE - BOARD_SDRAM_NCNB_SIZE))

#if defined(RT_USING_MTD_NAND)
#include <drivers/mtd_nand.h>
#define MTD_SPINAND_PARTITION_NUM 3
extern struct rt_mtd_nand_device mtd_partitions[MTD_SPINAND_PARTITION_NUM];
#endif

extern void rt_hw_board_init(void);
extern void nu_clock_init(void);
extern void nu_clock_deinit(void);
extern void nu_pin_init(void);
extern void nu_pin_deinit(void);

#endif /* __BOARD_H__ */

