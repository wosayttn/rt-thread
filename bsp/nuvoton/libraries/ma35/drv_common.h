/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __DRV_COMMON_H__
#define __DRV_COMMON_H__

#include <rtthread.h>
#include "NuMicro.h"

#if !defined(USE_MA35_RTP)

#include "interrupt.h"
#include "gic.h"
#include "mmu.h"
#include "gtimer.h"

#ifndef __REG32
#define __REG32(x)          (*((volatile unsigned int *)((rt_ubase_t)(x))))
#endif

#ifndef GIC_ACK_INTID_MASK
#define GIC_ACK_INTID_MASK  0x000003ffU
#endif
#ifndef ARM_GIC_NR_IRQS
#define ARM_GIC_NR_IRQS     256
#endif
#ifndef MAX_HANDLERS
#define MAX_HANDLERS        ARM_GIC_NR_IRQS
#endif
#ifndef ARM_GIC_MAX_NR
#define ARM_GIC_MAX_NR      1
#endif
#ifndef GIC_IRQ_START
#define GIC_IRQ_START       0
#endif

#define DDR_LIMIT_SIZE      0x100000000UL
#define UNCACHEABLE         0x100000000UL
#define NONCACHE_BASE       0x180000000UL
#define NONCACHE_SIZE       0x80000000UL
#define NONCACHE_END        (NONCACHE_BASE + NONCACHE_SIZE - 1UL)

rt_ubase_t platform_get_gic_dist_base(void);
rt_ubase_t platform_get_gic_cpu_base(void);
rt_uint32_t nu_cpu_dcache_line_size(void);

#define STR2(x) #x
#define STR(x) STR2(x)
#define INCBIN(name, file) \
    __asm__(".section .rodata\n" \
            ".global incbin_" STR(name) "_start\n" \
            ".balign 64\n" \
            "incbin_" STR(name) "_start:\n" \
            ".incbin \"" file "\"\n" \
            \
            ".global incbin_" STR(name) "_end\n" \
            ".balign 1\n" \
            "incbin_" STR(name) "_end:\n" \
            ".byte 0\n" \
    ); \
    extern const __attribute__((aligned(64))) unsigned char incbin_ ## name ## _start[]; \
    extern const unsigned char incbin_ ## name ## _end[];

#else

#include "interrupt.h"
#define DDR_LIMIT_SIZE      0xC0000000UL
#define UNCACHEABLE         0UL
#define NONCACHE_BASE       0x80000000UL
#define NONCACHE_SIZE       0x40000000UL
#define NONCACHE_END        (NONCACHE_BASE + NONCACHE_SIZE - 1UL)

#endif /* !defined(USE_MA35_RTP) */

#define REGION_ADDR_SRAM0       0x24000000UL
#define REGION_ADDR_DDR         (0x80020000UL | UNCACHEABLE)
#define REGION_MAXSIZE_SRAM0    (128UL * 1024UL)
#define REGION_MAXSIZE_DDR      (4UL * 1024UL * 1024UL - REGION_MAXSIZE_SRAM0)
#define REGION_MAXSIZE_LIMIT    (REGION_MAXSIZE_SRAM0 + REGION_MAXSIZE_DDR)

#ifndef __ASSEMBLY__
static inline rt_ubase_t nu_va2pa(rt_ubase_t addr)
{
#if !defined(USE_MA35_RTP)
    if ((addr >= NONCACHE_BASE) && (addr <= NONCACHE_END))
    {
        return addr - (rt_ubase_t)UNCACHEABLE;
    }
#endif
    return addr;
}

static inline rt_ubase_t nu_pa2va(rt_ubase_t addr)
{
#if !defined(USE_MA35_RTP)
    if ((addr >= 0x80000000UL) && (addr < DDR_LIMIT_SIZE))
    {
        return addr + (rt_ubase_t)UNCACHEABLE;
    }
#endif
    return addr;
}

#define VA2PA(x)                nu_va2pa((rt_ubase_t)(x))
#define PA2VA(x)                nu_pa2va((rt_ubase_t)(x))
#endif /* __ASSEMBLY__ */

#endif /* __DRV_COMMON_H__ */
