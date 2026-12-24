/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdint.h>
#include "nuc980.h"

#define REG32(addr) (*(volatile uint32_t *)(addr))

/* Stage-2 RT-Thread image layout in nand0 (Blocks 0..63) */
#define SPL_PAGE_SIZE       2048U
#define SPL_PAGES_PER_BLOCK 64U
#define SPL_START_BLOCK     16U             /* Byte offset 0x00200000 */
#define SPL_MAX_BLOCK       64U             /* End of nand0 partition (nand1 starts at block 64) */
#define SPL_LOAD_BYTES      (1536U * 1024U) /* Load 1.5 MB into DDR */
#define SPL_APP_ENTRY       0x00000000UL

/* QSPI0 register bitmasks */
#define SPL_QSPI_CTL_EN     (1UL << 0)
#define SPL_QSPI_CTL_TXNEG  (1UL << 2)
#define SPL_QSPI_CTL_8BIT   (8UL << 8)
#define SPL_QSPI_CTL_DATDIR (1UL << 20)
#define SPL_QSPI_CTL_QUAD   (1UL << 22)
#define SPL_QSPI_STS_BUSY   (1UL << 0)
#define SPL_QSPI_STS_RXEMP  (1UL << 8)
#define SPL_QSPI_STS_ENSTS  (1UL << 15)
#define SPL_QSPI_STS_TXFULL (1UL << 17)
#define SPL_QSPI_FIFO_CLR   ((1UL << 8) | (1UL << 9))

/* Standard SPI-NAND opcodes and registers */
#define SPINAND_CMD_RESET       0xFFU
#define SPINAND_CMD_READ_ID     0x9FU
#define SPINAND_CMD_GET_FEATURE 0x0FU
#define SPINAND_CMD_SET_FEATURE 0x1FU
#define SPINAND_CMD_PAGE_READ   0x13U
#define SPINAND_CMD_READ_NORMAL 0x03U
#define SPINAND_CMD_READ_QUAD   0x6BU
#define SPINAND_REG_CONFIG      0xB0U
#define SPINAND_REG_STATUS      0xC0U
#define SPINAND_CFG_QE_EN       0x01U
#define SPINAND_CFG_BUF_EN      0x08U
#define SPINAND_CFG_ECC_EN      0x10U
#define SPINAND_SR_OIP          0x01U
#define SPINAND_SR_ECC_MSK      0x30U
#define SPINAND_SR_ECC_UNCORR   0x20U
#define SPL_QSPI_TIMEOUT        500000U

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
        "bic r0, r0, #0x00000005\n"
        "orr r0, r0, #0x00001000\n" /* Enable I-Cache during SPL load */
        "mcr p15, 0, r0, c1, c0, 0\n"
        "ldr sp, =0x03880000\n"
        "bl spl_main\n"
        "1: b 1b\n");
}

static void spl_uart0_init(void)
{
    REG32(REG_CLK_HCLKEN) |= (1UL << 5);     /* PCLK0CKEN */
    REG32(REG_CLK_PCLKEN0) |= (1UL << 16);   /* UART0CKEN */
    REG32(REG_CLK_DIVCTL4) &= ~0x0000001FUL; /* UART0 clock from 12 MHz XIN */
    /* PF11=UART0_RXD, PF12=UART0_TXD */
    REG32(REG_SYS_GPF_MFPH) = (REG32(REG_SYS_GPF_MFPH) & ~0x000FF000UL) | 0x00011000UL;
    REG32(REG_UART0_FCR) = 0x06UL;
    REG32(REG_UART0_LCR) = 0x03UL;        /* 8-N-1 */
    REG32(REG_UART0_BAUD) = 0x30000066UL; /* 12 MHz / (102 + 2) = 115384 bps */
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

static void spl_qspi0_init(void)
{
    /* Enable PCLK1 & QSPI0 clock */
    REG32(REG_CLK_HCLKEN) |= (1UL << 6);  /* PCLK1CKEN */
    REG32(REG_CLK_PCLKEN1) |= (1UL << 4); /* QSPI0CKEN */

    /* PD2..PD7 = QSPI0_SS0, CLK, DO, DI, D2, D3 */
    REG32(REG_SYS_GPD_MFPL) = (REG32(REG_SYS_GPD_MFPL) & ~0xFFFFFF00UL) | 0x11111100UL;

    /* Reset QSPI0 controller */
    REG32(REG_SYS_APBIPRST1) |= (1UL << 4);
    REG32(REG_SYS_APBIPRST1) &= ~(1UL << 4);

    /* Ensure controller is disabled before configuring */
    REG32(REG_QSPI0_CTL) = 0UL;
    {
        uint32_t loops = SPL_QSPI_TIMEOUT;
        while (((REG32(REG_QSPI0_STATUS) & SPL_QSPI_STS_ENSTS) != 0UL) && (--loops > 0U))
        {
        }
    }

    /* PCLK1=150 MHz -> CLKDIV=1 gives 75 MHz SPI bus clock; manual SS HIGH */
    REG32(REG_QSPI0_CLKDIV) = 1UL;
    REG32(REG_QSPI0_SSCTL) = 0x05UL;
    REG32(REG_QSPI0_FIFOCTL) = SPL_QSPI_FIFO_CLR;

    /* Master, SPI Mode 0 (TXNEG=1, RXNEG=0, CLKPOL=0), 8-bit, SUSPITV=0, enable */
    REG32(REG_QSPI0_CTL) = SPL_QSPI_CTL_8BIT | SPL_QSPI_CTL_TXNEG | SPL_QSPI_CTL_EN;
}

static void spl_qspi_cs_low(void)
{
    REG32(REG_QSPI0_FIFOCTL) = SPL_QSPI_FIFO_CLR;
    REG32(REG_QSPI0_SSCTL) = 0x01UL;
}

static void spl_qspi_cs_high(void)
{
    uint32_t loops = SPL_QSPI_TIMEOUT;

    while (((REG32(REG_QSPI0_STATUS) & SPL_QSPI_STS_BUSY) != 0UL) && (--loops > 0U))
    {
    }
    REG32(REG_QSPI0_SSCTL) = 0x05UL;
}

static void spl_qspi_write(const uint8_t *tx_buf, uint32_t len)
{
    uint32_t tx_cnt = 0U;
    uint32_t rx_cnt = 0U;
    uint32_t loops = SPL_QSPI_TIMEOUT;

    while ((rx_cnt < len) && (loops > 0U))
    {
        if ((tx_cnt < len) && ((REG32(REG_QSPI0_STATUS) & SPL_QSPI_STS_TXFULL) == 0UL))
        {
            REG32(REG_QSPI0_TX) = (uint32_t)tx_buf[tx_cnt++];
            loops = SPL_QSPI_TIMEOUT;
        }

        if ((REG32(REG_QSPI0_STATUS) & SPL_QSPI_STS_RXEMP) == 0UL)
        {
            (void)REG32(REG_QSPI0_RX);
            rx_cnt++;
            loops = SPL_QSPI_TIMEOUT;
        }
        else
        {
            loops--;
        }
    }
}

static void spl_qspi_read(volatile uint8_t *rx_buf, uint32_t len)
{
    uint32_t tx_cnt = 0U;
    uint32_t rx_cnt = 0U;
    uint32_t loops = SPL_QSPI_TIMEOUT;

    while ((rx_cnt < len) && (loops > 0U))
    {
        if ((tx_cnt < len) && ((REG32(REG_QSPI0_STATUS) & SPL_QSPI_STS_TXFULL) == 0UL))
        {
            REG32(REG_QSPI0_TX) = 0xFFUL;
            tx_cnt++;
            loops = SPL_QSPI_TIMEOUT;
        }

        if ((REG32(REG_QSPI0_STATUS) & SPL_QSPI_STS_RXEMP) == 0UL)
        {
            rx_buf[rx_cnt++] = (uint8_t)REG32(REG_QSPI0_RX);
            loops = SPL_QSPI_TIMEOUT;
        }
        else
        {
            loops--;
        }
    }
}

static uint8_t spl_spinand_get_feature(uint8_t reg_addr)
{
    uint8_t cmd[2];
    volatile uint8_t val = 0xFFU;

    cmd[0] = SPINAND_CMD_GET_FEATURE;
    cmd[1] = reg_addr;

    spl_qspi_cs_low();
    spl_qspi_write(cmd, 2U);
    spl_qspi_read(&val, 1U);
    spl_qspi_cs_high();

    return val;
}

static uint8_t spl_spinand_wait_ready(void)
{
    uint32_t loops = SPL_QSPI_TIMEOUT;
    uint8_t sr = SPINAND_SR_OIP;

    while (loops-- > 0U)
    {
        sr = spl_spinand_get_feature(SPINAND_REG_STATUS);
        if ((sr & SPINAND_SR_OIP) == 0U)
        {
            return sr;
        }
    }

    return sr;
}

static void spl_spinand_set_feature(uint8_t reg_addr, uint8_t val)
{
    uint8_t cmd[3];

    cmd[0] = SPINAND_CMD_SET_FEATURE;
    cmd[1] = reg_addr;
    cmd[2] = val;

    spl_qspi_cs_low();
    spl_qspi_write(cmd, 3U);
    spl_qspi_cs_high();
    spl_spinand_wait_ready();
}

static uint8_t spl_spinand_read_mfr_id(void)
{
    uint8_t cmd = SPINAND_CMD_READ_ID;
    volatile uint8_t raw[4];

    spl_qspi_cs_low();
    spl_qspi_write(&cmd, 1U);
    spl_qspi_read(raw, 4U);
    spl_qspi_cs_high();

    return raw[1];
}

static int spl_spinand_page_load(uint32_t page)
{
    uint8_t cmd[4];
    uint8_t sr;

    cmd[0] = SPINAND_CMD_PAGE_READ;
    cmd[1] = (uint8_t)((page >> 16) & 0xFFU);
    cmd[2] = (uint8_t)((page >> 8) & 0xFFU);
    cmd[3] = (uint8_t)(page & 0xFFU);

    spl_qspi_cs_low();
    spl_qspi_write(cmd, 4U);
    spl_qspi_cs_high();
    sr = spl_spinand_wait_ready();

    if (((sr & SPINAND_SR_OIP) != 0U) || ((sr & SPINAND_SR_ECC_MSK) == SPINAND_SR_ECC_UNCORR))
    {
        return -1;
    }

    return 0;
}

static void spl_spinand_read_normal(uint16_t col, volatile uint8_t *dst, uint32_t len)
{
    uint8_t cmd[4];

    cmd[0] = SPINAND_CMD_READ_NORMAL;
    cmd[1] = (uint8_t)((col >> 8) & 0xFFU);
    cmd[2] = (uint8_t)(col & 0xFFU);
    cmd[3] = 0x00U; /* 8 dummy clock cycles */

    spl_qspi_cs_low();
    spl_qspi_write(cmd, 4U);
    spl_qspi_read(dst, len);
    spl_qspi_cs_high();
}

static void spl_spinand_read_quad(uint16_t col, volatile uint8_t *dst, uint32_t len)
{
    uint8_t cmd[4];
    uint32_t loops;

    cmd[0] = SPINAND_CMD_READ_QUAD;
    cmd[1] = (uint8_t)((col >> 8) & 0xFFU);
    cmd[2] = (uint8_t)(col & 0xFFU);
    cmd[3] = 0x00U; /* 8 dummy clock cycles on 1-wire */

    spl_qspi_cs_low();
    spl_qspi_write(cmd, 4U);
    loops = SPL_QSPI_TIMEOUT;
    while (((REG32(REG_QSPI0_STATUS) & SPL_QSPI_STS_BUSY) != 0UL) && (--loops > 0U))
    {
    }

    /* Switch QSPI0 to 4-wire Quad Input mode for payload */
    REG32(REG_QSPI0_CTL) = (REG32(REG_QSPI0_CTL) & ~SPL_QSPI_CTL_DATDIR) | SPL_QSPI_CTL_QUAD;
    spl_qspi_read(dst, len);
    loops = SPL_QSPI_TIMEOUT;
    while (((REG32(REG_QSPI0_STATUS) & SPL_QSPI_STS_BUSY) != 0UL) && (--loops > 0U))
    {
    }

    /* Restore 1-wire mode before deasserting CS */
    REG32(REG_QSPI0_CTL) &= ~SPL_QSPI_CTL_QUAD;
    spl_qspi_cs_high();
}

static int spl_spinand_block_is_bad(uint32_t blk)
{
    uint32_t idx;
    volatile uint8_t marker = 0xFFU;

    for (idx = 0U; idx < 2U; idx++)
    {
        spl_spinand_page_load((blk * SPL_PAGES_PER_BLOCK) + idx);
        spl_spinand_read_normal((uint16_t)SPL_PAGE_SIZE, &marker, 1U);
        if (marker != 0xFFU)
        {
            return 1;
        }
    }

    return 0;
}

static void spl_spinand_init(void)
{
    uint8_t reset_cmd = SPINAND_CMD_RESET;
    uint8_t mfr_id;
    uint8_t cfg;

    spl_qspi_cs_low();
    spl_qspi_write(&reset_cmd, 1U);
    spl_qspi_cs_high();
    spl_spinand_wait_ready();

    mfr_id = spl_spinand_read_mfr_id();
    cfg = spl_spinand_get_feature(SPINAND_REG_CONFIG);
    cfg |= SPINAND_CFG_ECC_EN;
    if (mfr_id == 0xEFU)
    {
        /* Winbond: enable BUF mode; never set bit 0 (SRP1) */
        cfg |= SPINAND_CFG_BUF_EN;
    }
    else
    {
        /* Non-Winbond ONFI SPI-NAND (e.g. GD/MXIC/Dosilicon): enable QE bit 0 */
        cfg |= SPINAND_CFG_QE_EN;
    }
    spl_spinand_set_feature(SPINAND_REG_CONFIG, cfg);
}

void spl_main(void)
{
    uint32_t dst_addr = SPL_APP_ENTRY;
    uint32_t remaining = SPL_LOAD_BYTES;
    uint32_t blk = SPL_START_BLOCK;
    uint32_t zero = 0U;

    /* Unlock system registers */
    do
    {
        REG32(REG_SYS_REGWPCTL) = 0x59UL;
        REG32(REG_SYS_REGWPCTL) = 0x16UL;
        REG32(REG_SYS_REGWPCTL) = 0x88UL;
    } while (REG32(REG_SYS_REGWPCTL) == 0UL);

    /* Close WDT to avoid IBR timeout during load */
    REG32(REG_WDT_CTL) &= ~(1UL << 7);

    spl_uart0_init();
    spl_qspi0_init();
    spl_spinand_init();

    spl_uart_puts("\r\n[NUC980 SPINAND SPL] Loading RT-Thread (75MHz Quad, 0x200000 -> 0x0) ...\r\n");

    while ((remaining > 0U) && (blk < SPL_MAX_BLOCK))
    {
        if (spl_spinand_block_is_bad(blk) == 0)
        {
            uint32_t p;

            for (p = 0U; (p < SPL_PAGES_PER_BLOCK) && (remaining > 0U); p++)
            {
                if (spl_spinand_page_load((blk * SPL_PAGES_PER_BLOCK) + p) != 0)
                {
                    spl_uart_puts("[NUC980 SPINAND SPL] ERROR: Uncorrectable ECC/timeout! Halting.\r\n");
                    while (1)
                    {
                    }
                }
                spl_spinand_read_quad(0U, (volatile uint8_t *)dst_addr, SPL_PAGE_SIZE);
                dst_addr += SPL_PAGE_SIZE;
                remaining = (remaining > SPL_PAGE_SIZE) ? (remaining - SPL_PAGE_SIZE) : 0U;
            }
        }
        blk++;
    }

    if (remaining > 0U)
    {
        spl_uart_puts("[NUC980 SPINAND SPL] ERROR: Truncated image (too many bad blocks)! Halting.\r\n");
        while (1)
        {
        }
    }

    spl_uart_puts("[NUC980 SPINAND SPL] Done, jumping to 0x0.\r\n");

    /* Disable I-Cache, drain write buffer, invalidate caches, and branch to 0x00000000 */
    __asm__ volatile(
        "mrc p15, 0, r1, c1, c0, 0\n"
        "bic r1, r1, #0x00001000\n"
        "mcr p15, 0, r1, c1, c0, 0\n"
        "mcr p15, 0, %0, c7, c10, 4\n"
        "mcr p15, 0, %0, c7, c7, 0\n"
        "bx %0\n"
        :
        : "r"(zero)
        : "r1", "memory");
}
