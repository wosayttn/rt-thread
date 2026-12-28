/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_PMIC)

#include "NuMicro.h"
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.pmic"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define RETRY_COUNT             3

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/
static void i2c0_master_rx(uint32_t u32Status);
static void i2c0_master_tx(uint32_t u32Status);

/* Static Variables ----------------------------------------------------------*/
static uint8_t g_u8DeviceAddr = 0xB0;
static uint8_t g_uPageNum;
static uint8_t g_u8RegAddr;
static uint8_t g_u8WriteData;

static volatile uint8_t g_u8RxData;
static volatile uint8_t g_u8DataLen;
static volatile uint8_t g_u8EndFlag = 0;

/* Functions Implementation --------------------------------------------------*/
static void i2c0_master_rx(uint32_t u32Status)
{
    if (u32Status == 0x08)
    {
        /* START has been transmitted and prepare SLA+W */
        I2C0->DAT = g_u8DeviceAddr | (g_uPageNum << 1);
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | I2C_CTL_SI;
    }
    else if (u32Status == 0x18)
    {
        /* SLA+W has been transmitted and ACK has been received */
        I2C0->DAT = g_u8RegAddr;
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | I2C_CTL_SI;
    }
    else if (u32Status == 0x20)
    {
        /* SLA+W has been transmitted and NACK has been received */
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | (I2C_CTL_STA | I2C_CTL_STO | I2C_CTL_SI);
    }
    else if (u32Status == 0x28)
    {
        /* DATA has been transmitted and ACK has been received */
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | (I2C_CTL_STA | I2C_CTL_SI); // repeat start
    }
    else if (u32Status == 0x10)
    {
        /* Repeat START has been transmitted and prepare SLA+R */
        I2C0->DAT = (g_u8DeviceAddr | (g_uPageNum << 1)) | 0x01;
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | I2C_CTL_SI;
    }
    else if (u32Status == 0x40)
    {
        /* SLA+R has been transmitted and ACK has been received */
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | I2C_CTL_SI;
    }
    else if (u32Status == 0x58)
    {
        /* DATA has been received and NACK has been returned */
        g_u8RxData = I2C0->DAT;
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | (I2C_CTL_STO | I2C_CTL_SI);
        g_u8EndFlag = 1;
    }
    else
    {
        LOG_E("Status 0x%x is NOT processed", u32Status);
    }
}

static void i2c0_master_tx(uint32_t u32Status)
{
    if (u32Status == 0x08)
    {
        /* START has been transmitted */
        I2C0->DAT = g_u8DeviceAddr | (g_uPageNum << 1); /* Write SLA+W to Register I2CDAT */
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | I2C_CTL_SI;
    }
    else if (u32Status == 0x18)
    {
        /* SLA+W has been transmitted and ACK has been received */
        I2C0->DAT = g_u8RegAddr;
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | I2C_CTL_SI;
    }
    else if (u32Status == 0x20)
    {
        /* SLA+W has been transmitted and NACK has been received */
        I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | (I2C_CTL_STA | I2C_CTL_STO | I2C_CTL_SI);
    }
    else if (u32Status == 0x28)
    {
        /* DATA has been transmitted and ACK has been received */
        if ((g_u8DataLen == 0) && (g_u8EndFlag == 0))
        {
            I2C0->DAT = g_u8WriteData;
            I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | I2C_CTL_SI;
            g_u8DataLen++;
        }
        else
        {
            g_u8DataLen = 0;
            I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | (I2C_CTL_STO | I2C_CTL_SI);
            g_u8EndFlag = 1;
        }
    }
    else
    {
        LOG_E("Status 0x%x is NOT processed", u32Status);
    }
}

static uint32_t ma35d1_write_i2c_data(uint32_t u32Addr, uint32_t u32Data)
{
    uint32_t I2C_TIME_OUT_COUNT = 0x20000;
    uint32_t u32Status;
    uint32_t u32time_out = 0;

    g_uPageNum = 0;
    g_u8RegAddr     = (uint8_t)u32Addr;
    g_u8WriteData   = (uint8_t)u32Data;
    g_u8EndFlag     = 0x0;

    I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | I2C_CTL_STA;

    while (1)
    {
        if (I2C0->CTL0 & I2C_CTL_SI)
        {
            u32time_out = 0;
            u32Status = I2C0->STATUS0;
            i2c0_master_tx(u32Status);
        }

        if (g_u8EndFlag)
        {
            break;
        }
        u32time_out++;
        if (u32time_out > I2C_TIME_OUT_COUNT)
        {
            LOG_E("i2c Write Time Out!");
            return 0;
        }
    }
    return 1;
}

static uint32_t ma35d1_read_i2c_data(uint32_t u32Addr, uint32_t *pu32Data)
{
    uint32_t I2C_TIME_OUT_COUNT = 0x200000;
    uint32_t u32Status;
    uint32_t u32time_out = 0;

    g_uPageNum = 0;
    g_u8RegAddr     = (uint8_t)u32Addr;
    g_u8EndFlag     = 0x0;

    I2C0->CTL0 = (I2C0->CTL0 & ~0x3c) | I2C_CTL_STA;

    while (1)
    {
        if (I2C0->CTL0 & I2C_CTL_SI)
        {
            u32time_out = 0;
            u32Status = I2C0->STATUS0;
            i2c0_master_rx(u32Status);
        }

        if (g_u8EndFlag)
        {
            break;
        }

        u32time_out++;
        if (u32time_out > I2C_TIME_OUT_COUNT)
        {
            LOG_E("i2c Read Time Out!");
            return 1;
        }
    }

    *pu32Data = g_u8RxData;
    return 2;
}

static uint32_t ma35d1_read_pmic_data(uint32_t u32Addr, uint32_t *pu32Data)
{
    int j = RETRY_COUNT;

    while (j > 0)
    {
        if (ma35d1_read_i2c_data(u32Addr, pu32Data) == 2)
        {
            return 1;
        }
        j--;
    }

    LOG_E("READ ERROR!");
    return 0;
}

static uint32_t ma35d1_write_pmic_data(uint32_t u32Addr, uint32_t u32Data)
{
    int j = RETRY_COUNT;

    while (j > 0)
    {
        if (ma35d1_write_i2c_data(u32Addr, u32Data) == 1)
        {
            return 1;
        }
        j--;
    }

    LOG_E("WRITE ERROR!");
    return 0;
}

static void ma35d1_i2c0_init(uint32_t sys_clk)
{
    unsigned long clk_rate;
    uint32_t u32Div, speed;

    outpw(0x40460208UL, inpw(0x40460208UL) | (0x3fffUL << 16)); // enable GPIO clock
    outpw(0x40460210UL, inpw(0x40460210UL) | (0x1UL << 0));     // I2C0 CLK

    outpw(0x40460098UL, ((inpw(0x40460098UL) & ~0x0f000000UL) | (0x6UL << 24))); // PD.6 I2C0_SDA
    outpw(0x40460098UL, ((inpw(0x40460098UL) & ~0xf0000000UL) | (0x6UL << 28))); // PD.7 I2C0_CLK
    outpw(0x400400F0UL, 0x5UL << 12); // pull high

    /* i2c_clk = 100KHz */
    clk_rate = sys_clk;
    speed = 100 * 1000;

    /* assume speed above 1000 are Hz-specified */
    if (speed > 1000) speed = speed / 1000;
    if (speed > 400) speed = 400;

    u32Div = (uint32_t)(((clk_rate * 10U) / (speed * 4U) + 5U) / 10U - 1U);

    I2C0->CLKDIV = u32Div;
    I2C0->CTL0 = I2C0->CTL0 | I2C_CTL0_I2CEN_Msk; /* i2c enable */
}

uint32_t ma35d1_set_cpu_voltage(uint32_t sys_clk, uint32_t u32Vol)
{
    uint32_t u32Data = 0;

    if ((u32Vol < 0x59) || (u32Vol > 0x68))
        return 0;

    ma35d1_i2c0_init(sys_clk);
    ma35d1_write_pmic_data(0xA4, u32Vol);
    ma35d1_read_pmic_data(0xA4, &u32Data);

    return (u32Data == u32Vol);
}

#endif /* defined(BSP_USING_PMIC) */
