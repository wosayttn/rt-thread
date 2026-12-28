/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __ASSEMBLY__
#define __ASSEMBLY__
#endif

#include <mmu.h>
#include <rtconfig.h>

#ifndef ARCH_SECONDARY_CPU_STACK_SIZE
#define ARCH_SECONDARY_CPU_STACK_SIZE   4096
#endif

#define ARM64_IMAGE_FLAG_BE_SHIFT           0
#define ARM64_IMAGE_FLAG_PAGE_SIZE_SHIFT    (ARM64_IMAGE_FLAG_BE_SHIFT + 1)
#define ARM64_IMAGE_FLAG_PHYS_BASE_SHIFT    (ARM64_IMAGE_FLAG_PAGE_SIZE_SHIFT + 2)

#define ARM64_IMAGE_FLAG_LE                 0
#define ARM64_IMAGE_FLAG_BE                 1
#define _HEAD_FLAG(field)                   (_HEAD_FLAG_##field << ARM64_IMAGE_FLAG_##field##_SHIFT)

#ifdef ARCH_CPU_BIG_ENDIAN
#define _HEAD_FLAG_BE                       ARM64_IMAGE_FLAG_BE
#else
#define _HEAD_FLAG_BE                       ARM64_IMAGE_FLAG_LE
#endif
#define _HEAD_FLAG_PAGE_SIZE                ((ARCH_PAGE_SHIFT - 10) / 2)
#define _HEAD_FLAG_PHYS_BASE                1
#define _HEAD_FLAGS                         (_HEAD_FLAG(BE) | _HEAD_FLAG(PAGE_SIZE) | _HEAD_FLAG(PHYS_BASE))

/* MA35D1 SYS registers and Generic Timer HXT frequency (12 MHz) */
#define MA35_SYS_BA_HI                      0x4046
#define MA35_SYS_IBR_HOLD_LO                0x0048
#define MA35_SYS_IBR_ACK_LO                 0x004C
#define MA35_SYS_RLKTZS_LO                  0x01A0
#define MA35_GTIMER_FRQ_LO                  0x1B00
#define MA35_GTIMER_FRQ_HI                  0x00B7

.macro get_phy, reg, symbol
    adrp    \reg, \symbol
    add     \reg, \reg, #:lo12:\symbol
.endm

.macro get_pvoff, tmp, out
    ldr     \tmp, =.boot_cpu_stack_top
    get_phy \out, .boot_cpu_stack_top
    sub     \out, \out, \tmp
.endm

    .section ".text.entrypoint","ax"

#ifdef RT_USING_OFW
_head:
    b       _start
    .long   0
    .quad   _text_offset
    .quad   _end - _head
    .quad   _HEAD_FLAGS
    .quad   0
    .quad   0
    .quad   0
    .ascii  "ARM\x64"
    .long   0
#endif /* RT_USING_OFW */

/* Callee-saved boot registers */
dtb_paddr .req x21
boot_arg0 .req x22
boot_arg1 .req x23
boot_arg2 .req x24
stack_top .req x25

    .global _start
_start:
    msr     daifset, #0xf

    mov     dtb_paddr, x0
    mov     boot_arg0, x1
    mov     boot_arg1, x2
    mov     boot_arg2, x3
    adr     x20, _start

    mrs     x0, CurrentEL
    lsr     x0, x0, #2
    and     x0, x0, #3

    cmp     x0, #3
    b.ne    .L_check_el2

    /* CurrentEL == EL3: Enable Cortex-A35 CPUECTLR_EL1.SMPEN */
    mrs     x0, S3_1_C15_C2_1
    orr     x0, x0, #(1 << 6)
    msr     S3_1_C15_C2_1, x0
    msr     cptr_el3, xzr
    isb

    /* Set Generic Timer frequency CNTFRQ_EL0 = 12000000 (12 MHz HXT) */
    mov     x0, #MA35_GTIMER_FRQ_LO
    movk    x0, #MA35_GTIMER_FRQ_HI, lsl #16
    msr     cntfrq_el0, x0

    mrs     x1, mpidr_el1
    and     x1, x1, #0xff
    cbz     x1, .L_el3_primary

    /* Secondary CPU1 at EL3: Acknowledge MA35D1 IBR release */
    mov     x0, #MA35_SYS_IBR_ACK_LO
    movk    x0, #MA35_SYS_BA_HI, lsl #16
    str     w20, [x0]
    dsb     sy

    /* Ensure EL1 MMU and caches are disabled prior to exception return */
    mrs     x0, sctlr_el1
    bic     x0, x0, #(1 << 0)
    bic     x0, x0, #(1 << 2)
    bic     x0, x0, #(1 << 12)
    msr     sctlr_el1, x0

    /* Drop from EL3 to Secure AArch64 EL1h */
    mov     x0, #((1 << 10) | (3 << 4))
    msr     scr_el3, x0
    mov     x0, #0x3C5
    msr     spsr_el3, x0
    adr     x0, .L_secondary_el1_hold
    msr     elr_el3, x0
    eret

.L_el3_primary:
    /*
     * Unlock SYS->RLKTZS (0x404601A0), SYS->RLKTZNS (0x404601A4), SYS->RLKSUBM (0x404601A8).
     * With MMU disabled at EL3, data accesses default to Normal Non-cacheable;
     * issue 'dsb sy' after each write to prevent store-buffer write coalescing.
     */
    mov     x0, #MA35_SYS_RLKTZS_LO
    movk    x0, #MA35_SYS_BA_HI, lsl #16
    mov     w2, #0x59
    mov     w3, #0x16
    mov     w4, #0x88
    mov     x5, #16
.L_unlock_tzs:
    str     w2, [x0]
    dsb     sy
    str     w3, [x0]
    dsb     sy
    str     w4, [x0]
    dsb     sy
    ldr     w6, [x0]
    cbnz    w6, .L_unlock_tzns
    subs    x5, x5, #1
    b.ne    .L_unlock_tzs
.L_unlock_tzns:
    str     w2, [x0, #4]
    dsb     sy
    str     w3, [x0, #4]
    dsb     sy
    str     w4, [x0, #4]
    dsb     sy
    str     w2, [x0, #8]
    dsb     sy
    str     w3, [x0, #8]
    dsb     sy
    str     w4, [x0, #8]
    dsb     sy

    /* Clear secondary CPU spin-table address before releasing CPU1 from IBR */
    get_phy x0, rt_secondary_cpu_boot_addr
    str     xzr, [x0]
    dc      civac, x0
    dsb     sy

    /* Release CPU1 from MA35D1 IBR holding pen (0x40460048 / 0x4046004C) */
    mov     x0, #MA35_SYS_IBR_HOLD_LO
    movk    x0, #MA35_SYS_BA_HI, lsl #16
    str     wzr, [x0, #4]
    dsb     sy

    mov     x10, #0x1000
.L_ibr_release_loop:
    subs    x10, x10, #1
    b.eq    .L_ibr_release_done
    str     w20, [x0]
    dsb     sy
    sev
    ldr     w2, [x0, #4]
    cmp     w20, w2
    b.ne    .L_ibr_release_loop
.L_ibr_release_done:

    /* Ensure EL1 MMU and caches are disabled prior to exception return */
    mrs     x0, sctlr_el1
    bic     x0, x0, #(1 << 0)
    bic     x0, x0, #(1 << 2)
    bic     x0, x0, #(1 << 12)
    msr     sctlr_el1, x0

    /* Drop from EL3 to Secure AArch64 EL1h */
    mov     x0, #((1 << 10) | (3 << 4))
    msr     scr_el3, x0
    mov     x0, #0x3C5
    msr     spsr_el3, x0
    adr     x0, .L_primary_el1_entry
    msr     elr_el3, x0
    eret

.L_check_el2:
    cmp     x0, #2
    b.ne    .L_el1_dispatch

    /* CurrentEL == EL2: Enable physical timer/counter for EL1 and drop to EL1h */
    mrs     x0, cnthctl_el2
    orr     x0, x0, #3
    msr     cnthctl_el2, x0
    msr     cntvoff_el2, xzr

    mov     x0, #(1 << 31)
    msr     hcr_el2, x0

    mov     x0, #0x3C5
    msr     spsr_el2, x0

    mrs     x1, mpidr_el1
    and     x1, x1, #0xff
    cbnz    x1, 1f
    adr     x0, .L_primary_el1_entry
    msr     elr_el2, x0
    eret
1:
    adr     x0, .L_secondary_el1_hold
    msr     elr_el2, x0
    eret

.L_el1_dispatch:
    mrs     x1, mpidr_el1
    and     x1, x1, #0xff
    cbnz    x1, .L_secondary_el1_hold

.L_primary_el1_entry:
    get_phy stack_top, .boot_cpu_stack_top
    msr     spsel, #1
    mov     sp, stack_top

#ifdef ARCH_USING_HW_THREAD_SELF
    msr     tpidrro_el0, xzr
#endif
    msr     tpidr_el1, xzr

    bl      .init_cpu_sys

    /* Clean & invalidate dirty boot cache lines to DDR before MMU setup */
    bl      __asm_flush_dcache_all

    bl      init_kernel_bss
    bl      init_cpu_stack_early

#ifdef RT_USING_OFW
    mov     x0, dtb_paddr
    bl      rt_hw_fdt_install_early
#endif

    ldr     x19, =rtthread_startup
    b       init_mmu_early

.L_secondary_el1_hold:
    get_phy x1, rt_secondary_cpu_boot_addr
1:
    ldr     x0, [x1]
    cbnz    x0, 2f
    wfe
    b       1b
2:
    br      x0

kernel_start:
    mov     x29, xzr
    mov     x30, x19
    br      x19

cpu_idle:
    wfe
    b       cpu_idle

#ifdef RT_USING_SMP
    .globl _secondary_cpu_entry
_secondary_cpu_entry:
    msr     daifset, #0xf

    bl      init_secondary_el

    mrs     x0, mpidr_el1
    and     x0, x0, #0xff
    bl      rt_hw_cpu_id_set
#ifdef ARCH_USING_HW_THREAD_SELF
    msr     tpidr_el1, xzr
#endif
    bl      rt_hw_cpu_id

    /* Set current secondary CPU stack top */
    sub     x0, x0, #1
    mov     x1, #ARCH_SECONDARY_CPU_STACK_SIZE
    get_phy x2, .secondary_cpu_stack_top
    msub    stack_top, x0, x1, x2

    bl      .init_cpu_sys
    bl      init_cpu_stack_early

    /* Invalidate CPU1 private L1 D-Cache before enabling SCTLR_EL1.C */
    mov     x0, #0
    mov     x1, #1
    bl      __asm_dcache_level
    dsb     sy
    isb

    ldr     x19, =rt_hw_secondary_cpu_bsp_start
    b       enable_mmu_early

init_secondary_el:
    mrs     x0, CurrentEL
    lsr     x0, x0, #2
    and     x0, x0, #3

    cmp     x0, #3
    b.ne    1f

    mrs     x0, S3_1_C15_C2_1
    orr     x0, x0, #(1 << 6)
    msr     S3_1_C15_C2_1, x0
    msr     cptr_el3, xzr
    isb

    mov     x0, #MA35_GTIMER_FRQ_LO
    movk    x0, #MA35_GTIMER_FRQ_HI, lsl #16
    msr     cntfrq_el0, x0

    mov     x0, #((1 << 10) | (3 << 4))
    msr     scr_el3, x0
    mov     x0, #0x3C5
    msr     spsr_el3, x0
    msr     elr_el3, x30
    eret
1:
    cmp     x0, #2
    b.ne    2f

    mrs     x0, cnthctl_el2
    orr     x0, x0, #3
    msr     cnthctl_el2, x0
    msr     cntvoff_el2, xzr
    mov     x0, #(1 << 31)
    msr     hcr_el2, x0
    mov     x0, #0x3C5
    msr     spsr_el2, x0
    msr     elr_el2, x30
    eret
2:
    ret
#endif /* RT_USING_SMP */

    .global ma35_tzs_unlock
ma35_tzs_unlock:
    mov     x0, #MA35_SYS_RLKTZS_LO
    movk    x0, #MA35_SYS_BA_HI, lsl #16
    mov     w1, #0x59
    mov     w2, #0x16
    mov     w3, #0x88
    mov     x4, #16
1:
    str     w1, [x0]
    str     w2, [x0]
    str     w3, [x0]
    ldr     w5, [x0]
    cbnz    w5, 2f
    subs    x4, x4, #1
    b.ne    1b
2:
    str     w1, [x0, #4]
    str     w2, [x0, #4]
    str     w3, [x0, #4]
    str     w1, [x0, #8]
    str     w2, [x0, #8]
    str     w3, [x0, #8]
    dsb     sy
    ret

.init_cpu_sys:
    mrs     x0, sctlr_el1
    bic     x0, x0, #(3 << 3)       /* Disable SP alignment check */
    bic     x0, x0, #(1 << 1)       /* Disable alignment check */
    bic     x0, x0, #(1 << 0)       /* Ensure MMU disabled before early setup */
    bic     x0, x0, #(1 << 2)       /* Ensure D-Cache disabled before early setup */
    msr     sctlr_el1, x0

    mrs     x0, cntkctl_el1
    orr     x0, x0, #3              /* Set EL0PCTEN | EL0VCTEN */
    msr     cntkctl_el1, x0

    mov     x0, #(3 << 20)          /* Enable FP/SIMD at EL0 and EL1 */
    msr     cpacr_el1, x0

    dsb     ish
    isb
    ret

init_kernel_bss:
    get_phy x1, __bss_start
    get_phy x2, __bss_end
    sub     x2, x2, x1

    and     x3, x2, #7
    ldr     x4, =~0x7
    and     x2, x2, x4

.clean_bss_loop_quad:
    cbz     x2, .clean_bss_loop_byte
    str     xzr, [x1], #8
    sub     x2, x2, #8
    b       .clean_bss_loop_quad

.clean_bss_loop_byte:
    cbz     x3, .clean_bss_end
    strb    wzr, [x1], #1
    sub     x3, x3, #1
    b       .clean_bss_loop_byte

.clean_bss_end:
    ret

init_cpu_stack_early:
    msr     spsel, #1
    mov     sp, stack_top
    ret

init_mmu_early:
    get_phy x0, .early_page_array
    bl      set_free_page

    get_phy x0, .early_tbl0_page
    get_phy x1, .early_tbl1_page

    get_pvoff x2, x3
    ldr     x2, =ARCH_EARLY_MAP_SIZE
    bl      rt_hw_mem_setup_early

    b       enable_mmu_early

enable_mmu_early:
    get_phy x0, .early_tbl0_page
    get_phy x1, .early_tbl1_page

    msr     ttbr0_el1, x0
    msr     ttbr1_el1, x1
    dsb     sy

    bl      mmu_tcr_init

    get_pvoff x1, x0
    mov     x1, stack_top
    sub     x1, x1, x0
    mov     sp, x1

    ldr     x30, =kernel_start

    mrs     x1, sctlr_el1
    orr     x1, x1, #(1 << 12)      /* I-Cache enable */
    orr     x1, x1, #(1 << 2)       /* D-Cache enable */
    orr     x1, x1, #(1 << 0)       /* MMU enable */
    msr     sctlr_el1, x1

    dsb     ish
    isb

    ic      ialluis
    dsb     ish
    isb

    tlbi    vmalle1
    dsb     ish
    isb

    ret

    .section ".data"
    .align 3
    .global rt_secondary_cpu_boot_addr
rt_secondary_cpu_boot_addr:
    .quad   0

    .section ".bss.noclean.cpus_stack"
    .align 12
.cpus_stack:
#if defined(RT_USING_SMP) && (RT_CPUS_NR > 1)
    .space (ARCH_SECONDARY_CPU_STACK_SIZE * (RT_CPUS_NR - 1))
#endif
.secondary_cpu_stack_top:
    .space ARCH_SECONDARY_CPU_STACK_SIZE
.boot_cpu_stack_top:

    .section ".bss.noclean.early_page"
    .align 12
.early_tbl0_page:
    .space ARCH_PAGE_SIZE
.early_tbl1_page:
    .space 4 * ARCH_PAGE_SIZE
.early_page_array:
    .space 24 * ARCH_PAGE_SIZE
