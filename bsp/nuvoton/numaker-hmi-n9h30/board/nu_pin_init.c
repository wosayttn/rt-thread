/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "board.h"

static void nu_pin_uart_init(void)
{
    /* UART0: PE[0, 1] */
    outpw(REG_SYS_GPE_MFPL, (inpw(REG_SYS_GPE_MFPL) & 0xffffff00UL) | 0x00000099UL);

#if defined(BSP_USING_UART1)
    /* UART1: PH[4, 7] */
    outpw(REG_SYS_GPH_MFPL, (inpw(REG_SYS_GPH_MFPL) & 0x0000ffffUL) | 0x99990000UL);
#endif
#if defined(BSP_USING_UART2)
    /* UART2: PF[11, 14] */
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & 0xf0000fffUL) | 0x09999000UL);
#endif
#if defined(BSP_USING_UART3)
    /* UART3: PE[12, 13] */
    outpw(REG_SYS_GPE_MFPH, (inpw(REG_SYS_GPE_MFPH) & 0xff00ffffUL) | 0x00990000UL);
#endif
#if defined(BSP_USING_UART4)
    /* UART4: PH[8, 11] */
    outpw(REG_SYS_GPH_MFPH, (inpw(REG_SYS_GPH_MFPH) & 0xffff0000UL) | 0x00009999UL);
#endif
#if defined(BSP_USING_UART5)
    /* UART5: PB[0, 1] */
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & 0xffffff00UL) | 0x00000099UL);
#endif
#if defined(BSP_USING_UART7)
    /* UART7: PI[1, 2] */
    outpw(REG_SYS_GPI_MFPL, (inpw(REG_SYS_GPI_MFPL) & 0xfffff00fUL) | 0x00000990UL);
#endif
#if defined(BSP_USING_UART8)
    /* UART8: PH[12, 15] */
    outpw(REG_SYS_GPH_MFPH, (inpw(REG_SYS_GPH_MFPH) & 0x0000ffffUL) | 0x99990000UL);
#endif
#if defined(BSP_USING_UART10)
    /* UART10: PB[12, 15] */
    outpw(REG_SYS_GPB_MFPH, (inpw(REG_SYS_GPB_MFPH) & 0x0000ffffUL) | 0x99990000UL);
#endif
}

#if defined(BSP_USING_EMAC)
static void nu_pin_emac_init(void)
{
#if defined(BSP_USING_EMAC0)
    /* EMAC0: PF[0, 9] */
    outpw(REG_SYS_GPF_MFPL, 0x11111111UL);
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & 0xffffff00UL) | 0x00000011UL);
#endif
#if defined(BSP_USING_EMAC1)
    /* EMAC1: PE[2, 11] */
    outpw(REG_SYS_GPE_MFPL, (inpw(REG_SYS_GPE_MFPL) & 0x000000ffUL) | 0x11111100UL);
    outpw(REG_SYS_GPE_MFPH, (inpw(REG_SYS_GPE_MFPH) & 0xffff0000UL) | 0x00001111UL);
#endif
}
#endif

#if defined(BSP_USING_SDH0)
static void nu_pin_sdh_init(void)
{
    /* SDH0: PD[0, 6] */
    outpw(REG_SYS_GPD_MFPL, (inpw(REG_SYS_GPD_MFPL) & 0xf0000000UL) | 0x06666666UL);
}
#endif

#if defined(BSP_USING_QSPI0)
static void nu_pin_spi_init(void)
{
    /* QSPI0: PB[6, 11] */
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & 0x00ffffffUL) | 0xbb000000UL);
    outpw(REG_SYS_GPB_MFPH, (inpw(REG_SYS_GPB_MFPH) & 0xffff0000UL) | 0x0000bbbbUL);
}
#endif

#if defined(BSP_USING_I2C)
static void nu_pin_i2c_init(void)
{
#if defined(BSP_USING_I2C0)
    /* I2C0: PG[0, 1] */
    outpw(REG_SYS_GPG_MFPL, (inpw(REG_SYS_GPG_MFPL) & 0xffffff00UL) | 0x00000088UL);
#endif
#if defined(BSP_USING_I2C1)
    /* I2C1: PG[2, 3] */
    outpw(REG_SYS_GPG_MFPL, (inpw(REG_SYS_GPG_MFPL) & 0xffff00ffUL) | 0x00008800UL);
#endif
}
#endif

#if defined(BSP_USING_PWM0) || defined(BOARD_USING_LCM)
static void nu_pin_pwm_init(void)
{
    /* Keep PB2 (PWM0, LCD_PWM) and PH3 (LCM_BLEN) driven LOW in GPIO mode at boot
     * so the LCD backlight stays OFF before VPOST scans valid frames;
     * PB3 (PWM1, BUZZER) is active-low, so keep PB3 HIGH / PWM1 idle-HIGH (muted). */
    nu_sys_ipclk_enable(GPIOCKEN);
    GPIO_ClrBit(GPIOB, BIT2);
    GPIO_OpenBit(GPIOB, BIT2, DIR_OUTPUT, NO_PULL_UP);
    GPIO_ClrBit(GPIOH, BIT3);
    GPIO_OpenBit(GPIOH, BIT3, DIR_OUTPUT, NO_PULL_UP);
    GPIO_SetBit(GPIOB, BIT3);
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & ~0x0000ff00UL) | 0x0000d000UL);
}
#endif

#if defined(BSP_USING_I2S)
static void nu_pin_i2s_init(void)
{
    /* I2S: PG[10, 14] */
    outpw(REG_SYS_GPG_MFPH, (inpw(REG_SYS_GPG_MFPH) & 0xf00000ffUL) | 0x08888800UL);
}
#endif

#if defined(BSP_USING_CAN0)
static void nu_pin_can_init(void)
{
    /* CAN0: PI[3, 4] */
    outpw(REG_SYS_GPI_MFPL, (inpw(REG_SYS_GPI_MFPL) & 0xfff00fffUL) | 0x000cc000UL);
}
#endif

#if defined(BSP_USING_HSUSBD)
static void nu_pin_usbd_init(void)
{
    /* USB0_VBUSVLD, PH0 */
    outpw(REG_SYS_GPH_MFPL, (inpw(REG_SYS_GPH_MFPL) & 0xfffffff0UL) | 0x00000007UL);
}
#endif

#if defined(BSP_USING_VPOST)
static void nu_pin_vpost_init(void)
{
    /* CLK: PG6, HSYNC: PG7 */
    outpw(REG_SYS_GPG_MFPL, (inpw(REG_SYS_GPG_MFPL) & 0x00ffffffUL) | 0x22000000UL);
    /* VSYNC: PG8, DEN: PG9 */
    outpw(REG_SYS_GPG_MFPH, (inpw(REG_SYS_GPG_MFPH) & 0xffffff00UL) | 0x00000022UL);

    /* DATA pin: 24bit RGB (PA[0..15] + PD[8..15]) */
    outpw(REG_SYS_GPA_MFPL, 0x22222222UL);
    outpw(REG_SYS_GPA_MFPH, 0x22222222UL);
    outpw(REG_SYS_GPD_MFPH, 0x22222222UL);
}
#endif

#if defined(BSP_USING_FMINAND)
static void nu_pin_fmi_init(void)
{
    /* select NAND function pins */
    if (inpw(REG_SYS_PWRON) & 0x08000000UL)
    {
        /* NAND: PI[1, 15], preserve PI0 */
        outpw(REG_SYS_GPI_MFPL, (inpw(REG_SYS_GPI_MFPL) & 0x0000000FUL) | 0x55555550UL);
        outpw(REG_SYS_GPI_MFPH, 0x55555555UL);
    }
    else
    {
        /* NAND: PC[0, 14], preserve PC15 */
        outpw(REG_SYS_GPC_MFPL, 0x55555555UL);
        outpw(REG_SYS_GPC_MFPH, (inpw(REG_SYS_GPC_MFPH) & 0xF0000000UL) | 0x05555555UL);
    }
}
#endif

void nu_pin_init(void)
{
    nu_pin_uart_init();
#if defined(BSP_USING_EMAC)
    nu_pin_emac_init();
#endif
#if defined(BSP_USING_SDH0)
    nu_pin_sdh_init();
#endif
#if defined(BSP_USING_QSPI0)
    nu_pin_spi_init();
#endif
#if defined(BSP_USING_I2C)
    nu_pin_i2c_init();
#endif
#if defined(BSP_USING_PWM0) || defined(BOARD_USING_LCM)
    nu_pin_pwm_init();
#endif
#if defined(BSP_USING_I2S)
    nu_pin_i2s_init();
#endif
#if defined(BSP_USING_CAN0)
    nu_pin_can_init();
#endif
#if defined(BSP_USING_VPOST)
    nu_pin_vpost_init();
#endif
#if defined(BSP_USING_FMINAND)
    nu_pin_fmi_init();
#endif
#if defined(BSP_USING_HSUSBD)
    nu_pin_usbd_init();
#endif
}

void nu_pin_deinit(void)
{
}
