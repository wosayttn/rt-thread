/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __BOARD_H__
#define __BOARD_H__

#include <rtthread.h>
#include "NuMicro.h"

#define BOARD_SDRAM_START   0x00000000UL
#define BOARD_SDRAM_SIZE    (4UL * 1024UL * 1024UL)

#if defined(__ARMCC_VERSION)
extern uint32_t __initial_sp;
#define BOARD_HEAP_START    ((void *)&__initial_sp)
#elif defined(__GNUC__)
extern int __bss_end;
#define BOARD_HEAP_START    ((void *)&__bss_end)
#else
#error "Unsupported toolchain"
#endif

#define BOARD_HEAP_END      ((void *)(BOARD_SDRAM_START + BOARD_SDRAM_SIZE))

void rt_hw_board_init(void);
void rt_hw_cpu_reset(void);
void nu_pin_init(void);

#endif /* __BOARD_H__ */
