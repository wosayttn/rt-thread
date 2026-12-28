/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __BOARD_H__
#define __BOARD_H__

#include <rtconfig.h>
#include "NuMicro.h"
#include "drv_sys.h"
#include "nutool_pincfg.h"

#define BOARD_SDRAM_START   0x80400000UL
#define BOARD_SDRAM_SIZE    0x0FC00000UL

#define BOARD_HEAP_END      ((void *)(BOARD_SDRAM_START + BOARD_SDRAM_SIZE))

#if defined(__ARMCC_VERSION)
extern int Image$$RW_IRAM1$$ZI$$Limit;
#define BOARD_HEAP_START    ((void *)&Image$$RW_IRAM1$$ZI$$Limit)
#elif defined(__GNUC__)
extern char _end;
#define BOARD_HEAP_START    ((void *)&_end)
#else
#error "Unsupported toolchain"
#endif

#if defined(RT_USING_MTD_NAND)
#include <drivers/mtd_nand.h>
#if defined(BOARD_USING_STORAGE_SPINAND) && defined(NU_PKG_USING_SPINAND)
#define MTD_SPINAND_PARTITION_NUM 3
extern struct rt_mtd_nand_device mtd_partitions[MTD_SPINAND_PARTITION_NUM];
#endif
#if defined(BSP_USING_NFI)
#define MTD_NFI_PARTITION_NUM 3
extern struct rt_mtd_nand_device mtd_partitions_nfi[MTD_NFI_PARTITION_NUM];
#endif
#endif

extern void rt_hw_board_init(void);
extern void nu_clock_init(void);
extern void nu_clock_deinit(void);

#endif /* __BOARD_H__ */
