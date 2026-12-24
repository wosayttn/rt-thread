/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "board.h"

static void nu_pin_uart_init(void)
{
    /* UART0: PF11=UART0_RXD, PF12=UART0_TXD */
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & ~0x000FF000UL) | 0x00011000UL);

#if defined(BSP_USING_UART1)
    /* UART1: PF9=UART1_RXD, PF10=UART1_TXD */
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & ~0x00000FF0UL) | 0x00000220UL);
#endif

#if defined(BSP_USING_UART4)
    /* UART4: PD12=UART4_TXD, PD13=UART4_RXD */
    outpw(REG_SYS_GPD_MFPH, (inpw(REG_SYS_GPD_MFPH) & ~0x00FF0000UL) | 0x00110000UL);
#endif

#if defined(BSP_USING_UART5)
    /* UART5: PG6=UART5_RXD, PG7=UART5_TXD */
    outpw(REG_SYS_GPG_MFPL, (inpw(REG_SYS_GPG_MFPL) & ~0xFF000000UL) | 0x22000000UL);
#endif
}

#if defined(BSP_USING_EMAC0)
static void nu_pin_emac_init(void)
{
    /* PE0..PE7: RMII0_RXERR, CRSDV, RXD1, RXD0, REFCLK, TXEN, TXD1, TXD0 */
    outpw(REG_SYS_GPE_MFPL, 0x11111111UL);
    /* PE8=RMII0_MDIO, PE9=RMII0_MDC */
    outpw(REG_SYS_GPE_MFPH, (inpw(REG_SYS_GPE_MFPH) & ~0x000000FFUL) | 0x00000011UL);
}
#endif

#if defined(BSP_USING_SDH1)
static void nu_pin_sdh_init(void)
{
    /* PF0..PF6: SD1_CMD, CLK, DATA0..DATA3, nCD */
    outpw(REG_SYS_GPF_MFPL, (inpw(REG_SYS_GPF_MFPL) & ~0x0FFFFFFFUL) | 0x02222222UL);
}
#endif

#if defined(BSP_USING_QSPI0)
static void nu_pin_qspi_init(void)
{
    /* PD2..PD7: QSPI0_SS0, CLK, DO, DI, D2, D3 */
    outpw(REG_SYS_GPD_MFPL, (inpw(REG_SYS_GPD_MFPL) & ~0xFFFFFF00UL) | 0x11111100UL);
}
#endif

#if defined(BSP_USING_SPI0)
static void nu_pin_spi_init(void)
{
    /* PD8..PD11: SPI0_SS0, CLK, DO, DI */
    outpw(REG_SYS_GPD_MFPH, (inpw(REG_SYS_GPD_MFPH) & ~0x0000FFFFUL) | 0x00001111UL);
}
#endif

#if defined(BSP_USING_I2C)
static void nu_pin_i2c_init(void)
{
#if defined(BSP_USING_I2C0)
    /* PA0=I2C0_SDA, PA1=I2C0_SCL */
    outpw(REG_SYS_GPA_MFPL, (inpw(REG_SYS_GPA_MFPL) & ~0x000000FFUL) | 0x00000033UL);
#endif

#if defined(BSP_USING_I2C1)
    /* PB4=I2C1_SCL, PB6=I2C1_SDA */
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & ~0x0F0F0000UL) | 0x02020000UL);
#endif

#if defined(BSP_USING_I2C2)
    /* PB5=I2C2_SCL, PB7=I2C2_SDA */
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & ~0xF0F00000UL) | 0x20200000UL);
#endif

#if defined(BSP_USING_I2C3)
    /* PD14=I2C3_SCL, PD15=I2C3_SDA */
    outpw(REG_SYS_GPD_MFPH, (inpw(REG_SYS_GPD_MFPH) & ~0xFF000000UL) | 0x33000000UL);
#endif
}
#endif

#if defined(BSP_USING_PWM0)
static void nu_pin_pwm_init(void)
{
    /* PF7=PWM02, PF8=PWM03 */
    outpw(REG_SYS_GPF_MFPL, (inpw(REG_SYS_GPF_MFPL) & ~0xF0000000UL) | 0x40000000UL);
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & ~0x0000000FUL) | 0x00000004UL);
}
#endif

#if defined(BSP_USING_I2S)
static void nu_pin_i2s_init(void)
{
    /* PA2..PA6: I2S_LRCK, BCLK, DI, DO, MCLK */
    outpw(REG_SYS_GPA_MFPL, (inpw(REG_SYS_GPA_MFPL) & ~0x0FFFFF00UL) | 0x02222200UL);
}
#endif

#if defined(BSP_USING_EBI)
static void nu_pin_ebi_init(void)
{
    /* PA7=EBI_nWE */
    outpw(REG_SYS_GPA_MFPL, (inpw(REG_SYS_GPA_MFPL) & ~0xF0000000UL) | 0x10000000UL);
    /* PA8=EBI_nRE, PA9=EBI_nCS0, PA10=EBI_ADDR10, PA11=EBI_ADDR9, PA12=EBI_ADDR8 */
    outpw(REG_SYS_GPA_MFPH, (inpw(REG_SYS_GPA_MFPH) & ~0x000FFFFFUL) | 0x00011111UL);
    /* PC0..PC15: EBI_DATA0..EBI_DATA15 */
    outpw(REG_SYS_GPC_MFPL, 0x11111111UL);
    outpw(REG_SYS_GPC_MFPH, 0x11111111UL);
}
#endif

#if defined(BSP_USING_ADC)
static void nu_pin_adc_init(void)
{
    /* PB0..PB3: ADC_AIN0..ADC_AIN3 */
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & ~0x0000FFFFUL) | 0x00008888UL);
}
#endif

static void nu_pin_jtag_init(void)
{
    /* PG11=JTAG0_TDO, PG12=JTAG0_TCK, PG13=JTAG0_TMS, PG14=JTAG0_TDI */
    outpw(REG_SYS_GPG_MFPH, (inpw(REG_SYS_GPG_MFPH) & ~0x0FFFF000UL) | 0x07777000UL);
}

static void nu_pin_gpio_init(void)
{
    /* PB8=LED_Y, PB13=LED_R */
    outpw(REG_SYS_GPB_MFPH, inpw(REG_SYS_GPB_MFPH) & ~0x00F0000FUL);
    /* PE10=KEY1, PE12=KEY2 */
    outpw(REG_SYS_GPE_MFPH, inpw(REG_SYS_GPE_MFPH) & ~0x000F0F00UL);
    /* PG0=CFG0, PG1=CFG1, PG3=CFG3, PG5=CFG5 */
    outpw(REG_SYS_GPG_MFPL, inpw(REG_SYS_GPG_MFPL) & ~0x00F0F0FFUL);
    /* PG8=CFG8, PG9=CFG9, PG15=LED_G */
    outpw(REG_SYS_GPG_MFPH, inpw(REG_SYS_GPG_MFPH) & ~0xF00000FFUL);
}

#if defined(BSP_USING_HSUSBD)
static void nu_pin_usbd_init(void)
{
    /* PE11=USB0_VBUSVLD */
    outpw(REG_SYS_GPE_MFPH, (inpw(REG_SYS_GPE_MFPH) & ~0x0000F000UL) | 0x00001000UL);
}
#endif

void nu_pin_init(void)
{
    nu_pin_uart_init();
#if defined(BSP_USING_EMAC0)
    nu_pin_emac_init();
#endif
#if defined(BSP_USING_SDH1)
    nu_pin_sdh_init();
#endif
#if defined(BSP_USING_QSPI0)
    nu_pin_qspi_init();
#endif
#if defined(BSP_USING_SPI0)
    nu_pin_spi_init();
#endif
#if defined(BSP_USING_I2C)
    nu_pin_i2c_init();
#endif
#if defined(BSP_USING_PWM0)
    nu_pin_pwm_init();
#endif
#if defined(BSP_USING_I2S)
    nu_pin_i2s_init();
#endif
#if defined(BSP_USING_EBI)
    nu_pin_ebi_init();
#endif
#if defined(BSP_USING_ADC)
    nu_pin_adc_init();
#endif
    nu_pin_jtag_init();
    nu_pin_gpio_init();
#if defined(BSP_USING_HSUSBD)
    nu_pin_usbd_init();
#endif
}

void nu_pin_deinit(void)
{
}
