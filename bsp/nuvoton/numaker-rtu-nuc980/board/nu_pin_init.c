/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "board.h"

static void nu_pin_uart_init(void)
{
    /* UART0: GPF11, GPF12 */
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & 0xFFF00FFFUL) | 0x00011000UL);

#if defined(BSP_USING_UART4)
    /* UART4: GPC9, GPC10 */
    outpw(REG_SYS_GPC_MFPH, (inpw(REG_SYS_GPC_MFPH) & 0xFFFFF00FUL) | 0x00000770UL);
#endif

#if defined(BSP_USING_UART8)
    /* UART8: GPC12, GPC13, GPC14 */
    outpw(REG_SYS_GPC_MFPH, (inpw(REG_SYS_GPC_MFPH) & 0xF000FFFFUL) | 0x07770000UL);
#endif
}

#if defined(BSP_USING_EMAC1)
static void nu_pin_emac_init(void)
{
    /* EMAC1 */
    outpw(REG_SYS_GPF_MFPL, 0x11111111UL);
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & 0xFFFFFF00UL) | 0x00000011UL);
}
#endif

#if defined(BSP_USING_QSPI0)
static void nu_pin_qspi_init(void)
{
    /* QSPI0: PD[2, 5] */
    outpw(REG_SYS_GPD_MFPL, (inpw(REG_SYS_GPD_MFPL) & 0xFF0000FFUL) | 0x00111100UL);
}
#endif

#if defined(BSP_USING_SPI0)
static void nu_pin_spi_init(void)
{
    /* SPI0: PC[4, 8] */
    outpw(REG_SYS_GPC_MFPL, (inpw(REG_SYS_GPC_MFPL) & 0xF000FFFFUL) | 0x05560000UL);
    outpw(REG_SYS_GPC_MFPH, (inpw(REG_SYS_GPC_MFPH) & 0xFFFFFFF0UL) | 0x00000005UL);
}
#endif

#if defined(BSP_USING_I2C1)
static void nu_pin_i2c_init(void)
{
    /* I2C1: PB4, PB6 */
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & 0xF0F0FFFFUL) | 0x02020000UL);
}
#endif

#if defined(BSP_USING_CAN3)
static void nu_pin_can_init(void)
{
    /* CAN3: PA0, PA1 */
    outpw(REG_SYS_GPA_MFPL, (inpw(REG_SYS_GPA_MFPL) & 0xFFFFFF00UL) | 0x00000077UL);
}
#endif

void nu_pin_init(void)
{
    nu_pin_uart_init();
#if defined(BSP_USING_EMAC1)
    nu_pin_emac_init();
#endif
#if defined(BSP_USING_QSPI0)
    nu_pin_qspi_init();
#endif
#if defined(BSP_USING_SPI0)
    nu_pin_spi_init();
#endif
#if defined(BSP_USING_I2C1)
    nu_pin_i2c_init();
#endif
#if defined(BSP_USING_CAN3)
    nu_pin_can_init();
#endif
}

void nu_pin_deinit(void)
{
}

