/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdint.h>
#include "N9H30.h"

#define REG32(addr)             (*(volatile uint32_t *)(addr))

/* Stage-2 RT-Thread image layout in nand0 (Blocks 0..63) */
#define SPL_PAGE_SIZE           2048U
#define SPL_OOB_SIZE            64U
#define SPL_PAGES_PER_BLOCK     64U
#define SPL_START_BLOCK         16U               /* Byte offset 0x00200000 */
#define SPL_MAX_BLOCK           64U               /* End of nand0 partition */
#define SPL_LOAD_BYTES          (1536U * 1024U)   /* Load 1.5 MB into DDR */
#define SPL_APP_ENTRY           0x00000000UL
#define SPL_POLL_TIMEOUT        500000U

extern uint32_t __bss_start;
extern uint32_t __bss_end;

__attribute__((section(".text.entry"), naked)) void _start(void)
{
    __asm__ volatile(
        "mrs r0, cpsr\n"
        "bic r0, r0, #0x1f\n"
        "orr r0, r0, #0xd3\n"
        "msr cpsr_cxsf, r0\n"
        "mov r0, #0\n"
        "mcr p15, 0, r0, c7, c7, 0\n"
        "mcr p15, 0, r0, c8, c7, 0\n"
        "mrc p15, 0, r0, c1, c0, 0\n"
        "bic r0, r0, #0x00001000\n"
        "bic r0, r0, #0x00000005\n"
        "mcr p15, 0, r0, c1, c0, 0\n"
        "ldr sp, =0x03880000\n"
        "bl spl_main\n"
        "1: b 1b\n"
    );
}

static void spl_uart0_init(void)
{
    REG32(REG_CLK_HCLKEN) |= (1UL << 5);                  /* PCLKCKEN */
    REG32(REG_CLK_PCLKEN0) |= (1UL << 3) | (1UL << 16);   /* GPIOCKEN | UART0CKEN */
    REG32(REG_CLK_DIVCTL4) &= ~0x0000001FUL;              /* UART0 clock from 12 MHz XIN */
    REG32(REG_SYS_GPE_MFPL) = (REG32(REG_SYS_GPE_MFPL) & ~0x000000FFUL) | 0x00000099UL;
    REG32(REG_UART0_FCR) = 0x06UL;
    REG32(REG_UART0_LCR) = 0x03UL;                        /* 8-N-1 */
    REG32(REG_UART0_BAUD) = 0x30000066UL;                 /* 12 MHz / (102 + 2) = 115384 bps */
}

static void spl_uart_puts(const char *str)
{
    uint32_t loops;

    while (*str != '\0')
    {
        loops = 50000U;
        while (((REG32(REG_UART0_FSR) & (1UL << 23)) != 0UL) && (--loops > 0U))
        {
        }
        REG32(REG_UART0_THR) = (uint8_t)(*str++);
    }

    loops = 50000U;
    while (((REG32(REG_UART0_FSR) & (1UL << 28)) == 0UL) && (--loops > 0U))
    {
    }
}

static int spl_nand_wait_ready(void)
{
    uint32_t loops = SPL_POLL_TIMEOUT;

    while (((REG32(REG_NANDINTSTS) & 0x00040000UL) == 0UL) && (--loops > 0U))
    {
    }

    return (loops > 0U) ? 0 : -1;
}

static void spl_nand_send_addr(int32_t col, int32_t page)
{
    if (col >= 0)
    {
        REG32(REG_NANDADDR) = (uint32_t)col & 0xFFU;
        if (page >= 0)
        {
            REG32(REG_NANDADDR) = ((uint32_t)col >> 8) & 0xFFU;
        }
        else
        {
            REG32(REG_NANDADDR) = (((uint32_t)col >> 8) & 0xFFU) | 0x80000000UL;
        }
    }

    if (page >= 0)
    {
        REG32(REG_NANDADDR) = (uint32_t)page & 0xFFU;
        REG32(REG_NANDADDR) = (((uint32_t)page >> 8) & 0xFFU) | 0x80000000UL;
    }
}

static void spl_nand_read_oob(uint32_t page, uint8_t *oob, uint32_t len)
{
    uint32_t i;

    REG32(REG_NANDCTL) = (REG32(REG_NANDCTL) & ~0x06000000UL) | 0x04000000UL;
    REG32(REG_NANDCMD) = 0x00U;
    spl_nand_send_addr((int32_t)SPL_PAGE_SIZE, (int32_t)page);
    REG32(REG_NANDCMD) = 0x30U;
    spl_nand_wait_ready();

    for (i = 0U; i < len; i++)
    {
        oob[i] = (uint8_t)REG32(REG_NANDDATA);
    }
}

static int spl_nand_block_is_bad(uint32_t blk)
{
    uint32_t idx;
    uint8_t marker = 0xFFU;

    for (idx = 0U; idx < 2U; idx++)
    {
        spl_nand_read_oob((blk * SPL_PAGES_PER_BLOCK) + idx, &marker, 1U);
        if (marker != 0xFFU)
        {
            return 1;
        }
    }

    return 0;
}

static void spl_bch_t4_correct_field(uint32_t field_idx,
                                     uint32_t err_cnt,
                                     volatile uint8_t *page_buf)
{
    uint8_t err_data[4];
    uint32_t err_addr[4];
    uint32_t val;
    uint32_t i;
    volatile uint8_t *field_buf = page_buf + ((field_idx - 1U) * 512U);

    if (err_cnt > 4U)
    {
        err_cnt = 4U;
    }

    val = REG32(REG_NANDECCED0);
    err_data[0] = (uint8_t)(val & 0xFFU);
    err_data[1] = (uint8_t)((val >> 8) & 0xFFU);
    err_data[2] = (uint8_t)((val >> 16) & 0xFFU);
    err_data[3] = (uint8_t)((val >> 24) & 0xFFU);

    for (i = 0U; i < 2U; i++)
    {
        uint32_t addr = REG32(REG_NANDECCEA0 + (i * 4U));
        err_addr[i * 2U + 0U] = addr & 0x07FFU;
        err_addr[i * 2U + 1U] = (addr >> 16) & 0x07FFU;
    }

    for (i = 0U; i < err_cnt; i++)
    {
        if (err_addr[i] < 512U)
        {
            field_buf[err_addr[i]] ^= err_data[i];
        }
    }
}

static int spl_nand_read_page_bch(uint32_t page, uint8_t *dst)
{
    uint8_t oob[SPL_OOB_SIZE];
    uint32_t i;
    uint32_t all_ff = 1U;
    uint32_t loops;
    int ecc_err = 0;
    volatile uint8_t *uncached_dst = (volatile uint8_t *)(((uint32_t)dst) | 0x80000000UL);
    volatile uint8_t *smra = (volatile uint8_t *)REG_NANDRA0;

    spl_nand_read_oob(page, oob, SPL_OOB_SIZE);
    for (i = 0U; i < SPL_OOB_SIZE; i++)
    {
        if (oob[i] != 0xFFU)
        {
            all_ff = 0U;
            break;
        }
    }

    for (i = 0U; i < SPL_OOB_SIZE; i++)
    {
        smra[i] = oob[i];
    }

    loops = SPL_POLL_TIMEOUT;
    while (((REG32(REG_FMI_DMACTL) & 0x200UL) != 0UL) && (--loops > 0U))
    {
    }
    if (loops == 0U)
    {
        return -1;
    }

    REG32(REG_FMI_DMACTL) |= 0x03UL;
    loops = SPL_POLL_TIMEOUT;
    while (((REG32(REG_FMI_DMACTL) & 0x02UL) != 0UL) && (--loops > 0U))
    {
    }
    if (loops == 0U)
    {
        return -1;
    }

    REG32(REG_NANDINTSTS) = 0x405UL;
    REG32(REG_NANDINTEN) &= ~0x05UL;
    REG32(REG_FMI_DMASA) = (uint32_t)uncached_dst;
    REG32(REG_FMI_DMAINTEN) = 0x01UL;
    REG32(REG_NANDRACTL) = SPL_OOB_SIZE;

    if (all_ff == 0U)
    {
        REG32(REG_NANDCTL) = (REG32(REG_NANDCTL) & ~0x007C0000UL) | 0x00080000UL | 0x00800080UL;
    }
    else
    {
        REG32(REG_NANDCTL) &= ~0x00800080UL;
    }

    REG32(REG_NANDCTL) = (REG32(REG_NANDCTL) & ~0x06000000UL) | 0x04000000UL;
    REG32(REG_NANDCMD) = 0x00U;
    spl_nand_send_addr(0, (int32_t)page);
    REG32(REG_NANDCMD) = 0x30U;
    if (spl_nand_wait_ready() != 0)
    {
        return -1;
    }

    REG32(REG_NANDCTL) |= 0x02UL;
    loops = SPL_POLL_TIMEOUT;
    if (all_ff == 0U)
    {
        do
        {
            if ((REG32(REG_NANDINTSTS) & 0x04UL) != 0UL)
            {
                uint32_t st = REG32(REG_NANDECCES0);
                uint32_t sub;

                for (sub = 1U; sub <= 4U; sub++)
                {
                    uint32_t field_st = st & 0x03U;
                    if (field_st == 0x01U)
                    {
                        spl_bch_t4_correct_field(sub, (st >> 2) & 0x1FU, uncached_dst);
                    }
                    else if (field_st >= 0x02U)
                    {
                        ecc_err = -1;
                    }
                    st >>= 8;
                }
                REG32(REG_NANDINTSTS) = 0x04UL;
            }
        }
        while ((((REG32(REG_NANDINTSTS) & 0x01UL) == 0UL) ||
                ((REG32(REG_NANDINTSTS) & 0x04UL) != 0UL)) && (--loops > 0U));
    }
    else
    {
        while (((REG32(REG_NANDINTSTS) & 0x01UL) == 0UL) && (--loops > 0U))
        {
        }
    }

    REG32(REG_NANDINTSTS) = 0x01UL;
    return ((loops > 0U) && (ecc_err == 0)) ? 0 : -1;
}

void spl_main(void)
{
    uint8_t *dst = (uint8_t *)SPL_APP_ENTRY;
    uint32_t remaining = SPL_LOAD_BYTES;
    uint32_t blk = SPL_START_BLOCK;
    uint32_t ctl;
    uint32_t zero = 0U;
    uint32_t loops;
    uint32_t *bss;
    void (*entry)(void) = (void (*)(void))SPL_APP_ENTRY;

    for (bss = &__bss_start; bss < &__bss_end; bss++)
    {
        *bss = 0UL;
    }

    loops = 10000U;
    do
    {
        REG32(REG_SYS_REGWPCTL) = 0x59UL;
        REG32(REG_SYS_REGWPCTL) = 0x16UL;
        REG32(REG_SYS_REGWPCTL) = 0x88UL;
    }
    while ((REG32(REG_SYS_REGWPCTL) == 0UL) && (--loops > 0U));

    REG32(REG_WDT_CTL) &= ~(1UL << 7);
    REG32(REG_CLK_HCLKEN) |= (1UL << 20) | (1UL << 21);

    spl_uart0_init();

    if ((REG32(REG_SYS_PWRON) & 0x08000000UL) != 0UL)
    {
        REG32(REG_SYS_GPI_MFPL) = (REG32(REG_SYS_GPI_MFPL) & 0x0000000FUL) | 0x55555550UL;
        REG32(REG_SYS_GPI_MFPH) = 0x55555555UL;
    }
    else
    {
        REG32(REG_SYS_GPC_MFPL) = 0x55555555UL;
        REG32(REG_SYS_GPC_MFPH) = (REG32(REG_SYS_GPC_MFPH) & 0xF0000000UL) | 0x05555555UL;
    }

    REG32(REG_FMI_CTL) = 0x08UL;
    REG32(REG_NANDTMCTL) = 0x00020305UL;
    REG32(REG_NANDCTL) = (REG32(REG_NANDCTL) & ~0x06000000UL) | 0x04000000UL;
    REG32(REG_NANDECTL) = 0x01UL;
    REG32(REG_NANDCTL) |= 0x01UL;
    loops = SPL_POLL_TIMEOUT;
    while (((REG32(REG_NANDCTL) & 0x01UL) != 0UL) && (--loops > 0U))
    {
    }

    REG32(REG_NANDRACTL) = SPL_OOB_SIZE;
    ctl = REG32(REG_NANDCTL);
    ctl &= ~(0x00030000UL | 0x007C0000UL);
    ctl |= 0x00010000UL | 0x00080000UL | 0x00000110UL | 0x00800080UL;
    REG32(REG_NANDCTL) = ctl;

    REG32(REG_NANDCMD) = 0xFFU;
    for (volatile int d = 0; d < 2000; d++)
    {
    }
    spl_nand_wait_ready();

    spl_uart_puts("\r\n[N9H30 NAND SPL] Loading RT-Thread (0x200000 -> 0x0) ...\r\n");

    while ((remaining > 0U) && (blk < SPL_MAX_BLOCK))
    {
        if (spl_nand_block_is_bad(blk) == 0)
        {
            uint32_t p;
            for (p = 0U; (p < SPL_PAGES_PER_BLOCK) && (remaining > 0U); p++)
            {
                if (spl_nand_read_page_bch((blk * SPL_PAGES_PER_BLOCK) + p, dst) != 0)
                {
                    spl_uart_puts("[N9H30 NAND SPL] ERROR: Uncorrectable ECC/timeout! Halting.\r\n");
                    while (1)
                    {
                    }
                }
                dst += SPL_PAGE_SIZE;
                remaining = (remaining > SPL_PAGE_SIZE) ? (remaining - SPL_PAGE_SIZE) : 0U;
            }
        }
        blk++;
    }

    if (remaining > 0U)
    {
        spl_uart_puts("[N9H30 NAND SPL] ERROR: Truncated image (too many bad blocks)! Halting.\r\n");
        while (1)
        {
        }
    }

    spl_uart_puts("[N9H30 NAND SPL] Done, jumping to 0x0.\r\n");

    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" : : "r"(zero) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c7, 0" : : "r"(zero) : "memory");

    entry();
}
