/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Pin multi-function init for NuMaker-HMI-N9H31 (N9H31K51IFC).
 */

#include "board.h"

static void nu_pin_uart_init(void)
{
    /* PE0=UART0_TXD, PE1=UART0_RXD */
    outpw(REG_SYS_GPE_MFPL, (inpw(REG_SYS_GPE_MFPL) & ~0x000000ffUL) | 0x00000099UL);
#if defined(BSP_USING_UART1)
    /* PI5=UART1_TXD, PI6=UART1_RXD, PI7=UART1_RTS, PI8=UART1_CTS */
    outpw(REG_SYS_GPI_MFPL, (inpw(REG_SYS_GPI_MFPL) & ~0xfff00000UL) | 0x99900000UL);
    outpw(REG_SYS_GPI_MFPH, (inpw(REG_SYS_GPI_MFPH) & ~0x0000000fUL) | 0x00000009UL);
#endif
#if defined(BSP_USING_UART3)
    /* PE12=UART3_TXD, PE13=UART3_RXD */
    outpw(REG_SYS_GPE_MFPH, (inpw(REG_SYS_GPE_MFPH) & ~0x00ff0000UL) | 0x00aa0000UL);
#endif
#if defined(BSP_USING_UART8)
    /* PI12=UART8_TXD, PI13=UART8_RXD, PI14=UART8_RTS, PI15=UART8_CTS */
    outpw(REG_SYS_GPI_MFPH, (inpw(REG_SYS_GPI_MFPH) & ~0xffff0000UL) | 0x99990000UL);
#endif
#if defined(BSP_USING_UART10)
    /* PB12=UART10_TXD, PB13=UART10_RXD */
    outpw(REG_SYS_GPB_MFPH, (inpw(REG_SYS_GPB_MFPH) & ~0x00ff0000UL) | 0x00990000UL);
#endif
}

#if defined(BSP_USING_EMAC0)
static void nu_pin_emac_init(void)
{
    /* PF0..PF7: RMII0_MDC, MDIO, TX0, TX1, TXEN, REFCLK, RX0, RX1 */
    outpw(REG_SYS_GPF_MFPL, 0x11111111UL);
    /* PF8=RMII0_CRSDV, PF9=RMII0_RXERR */
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & ~0x000000ffUL) | 0x00000011UL);
}
#endif

#if defined(BSP_USING_SDH0)
static void nu_pin_sdh_init(void)
{
    /* PD0..PD6: SD0_CMD, CLK, DATA0..DATA3, CD */
    outpw(REG_SYS_GPD_MFPL, (inpw(REG_SYS_GPD_MFPL) & ~0x0fffffffUL) | 0x06666666UL);
}
#endif

#if defined(BSP_USING_QSPI0)
static void nu_pin_spi_init(void)
{
    /* PB6=SPI0_SS0, PB7=SPI0_CLK */
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & ~0xff000000UL) | 0xbb000000UL);
    /* PB8=SPI0_DO, PB9=SPI0_DI, PB10=SPI0_DATA2, PB11=SPI0_DATA3 */
    outpw(REG_SYS_GPB_MFPH, (inpw(REG_SYS_GPB_MFPH) & ~0x0000ffffUL) | 0x0000bbbbUL);
}
#endif

#if defined(BSP_USING_I2C0)
static void nu_pin_i2c_init(void)
{
    /* PG0=I2C0_SCL, PG1=I2C0_SDA */
    outpw(REG_SYS_GPG_MFPL, (inpw(REG_SYS_GPG_MFPL) & ~0x000000ffUL) | 0x00000088UL);
}
#endif

#if defined(BSP_USING_PWM0) || defined(BOARD_USING_LCM)
static void nu_pin_pwm_init(void)
{
    /* Keep PH2 (LCD_PWM) driven LOW in GPIO mode at boot so backlight stays OFF;
     * PH3 (BUZZER) is active-low, so keep PH3 HIGH / PWM3 idle-HIGH (muted). */
    nu_sys_ipclk_enable(GPIOCKEN);
    GPIO_ClrBit(GPIOH, BIT2);
    GPIO_SetBit(GPIOH, BIT3);
    GPIO_OpenBit(GPIOH, BIT2, DIR_OUTPUT, NO_PULL_UP);
    outpw(REG_SYS_GPH_MFPL, (inpw(REG_SYS_GPH_MFPL) & ~0x0000ff00UL) | 0x0000d000UL);
}
#endif

#if defined(BSP_USING_I2S)
static void nu_pin_i2s_init(void)
{
    /* PG10=I2S_MCLK, PG11=I2S_DO, PG12=I2S_DI, PG13=I2S_BCLK, PG14=I2S_LRCK */
    outpw(REG_SYS_GPG_MFPH, (inpw(REG_SYS_GPG_MFPH) & ~0x0fffff00UL) | 0x08888800UL);
}
#endif

#if defined(BSP_USING_CAN0)
static void nu_pin_can_init(void)
{
    /* PI3=CAN0_RXD, PI4=CAN0_TXD */
    outpw(REG_SYS_GPI_MFPL, (inpw(REG_SYS_GPI_MFPL) & ~0x000ff000UL) | 0x000cc000UL);
}
#endif

#if defined(BSP_USING_VPOST)
static void nu_pin_vpost_init(void)
{
    /* PA0..PA15: LCD_DATA0..LCD_DATA15 */
    outpw(REG_SYS_GPA_MFPL, 0x22222222UL);
    outpw(REG_SYS_GPA_MFPH, 0x22222222UL);
    /* PD8..PD15: LCD_DATA16..LCD_DATA23 */
    outpw(REG_SYS_GPD_MFPH, 0x22222222UL);
    /* PG6=LCD_CLK, PG7=LCD_HSYNC, PG8=LCD_VSYNC, PG9=LCD_DEN */
    outpw(REG_SYS_GPG_MFPL, (inpw(REG_SYS_GPG_MFPL) & ~0xff000000UL) | 0x22000000UL);
    outpw(REG_SYS_GPG_MFPH, (inpw(REG_SYS_GPG_MFPH) & ~0x000000ffUL) | 0x00000022UL);
}
#endif

static void nu_pin_gpio_init(void)
{
    /* PD7=LCD_CS */
    outpw(REG_SYS_GPD_MFPL, inpw(REG_SYS_GPD_MFPL) & ~0xf0000000UL);
    /* PF10=LED2 */
    outpw(REG_SYS_GPF_MFPH, inpw(REG_SYS_GPF_MFPH) & ~0x00000f00UL);
    /* PH1=KEY2 */
    outpw(REG_SYS_GPH_MFPL, inpw(REG_SYS_GPH_MFPL) & ~0x000000f0UL);
    /* PI1=LCD_INT */
    outpw(REG_SYS_GPI_MFPL, inpw(REG_SYS_GPI_MFPL) & ~0x000000f0UL);
    /* PI9=KEY1, PI10=LED1, PI11=LCD_RST */
    outpw(REG_SYS_GPI_MFPH, inpw(REG_SYS_GPI_MFPH) & ~0x0000fff0UL);
}

#if defined(BSP_USING_HSUSBD)
static void nu_pin_usbd_init(void)
{
    /* PH0=USB0_VBUSVLD */
    outpw(REG_SYS_GPH_MFPL, (inpw(REG_SYS_GPH_MFPL) & ~0x0000000fUL) | 0x00000007UL);
}
#endif

void nu_pin_init(void)
{
    nu_pin_uart_init();
#if defined(BSP_USING_EMAC0)
    nu_pin_emac_init();
#endif
#if defined(BSP_USING_SDH0)
    nu_pin_sdh_init();
#endif
#if defined(BSP_USING_QSPI0)
    nu_pin_spi_init();
#endif
#if defined(BSP_USING_I2C0)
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
    nu_pin_gpio_init();
#if defined(BSP_USING_HSUSBD)
    nu_pin_usbd_init();
#endif
}

void nu_pin_deinit(void)
{
}
