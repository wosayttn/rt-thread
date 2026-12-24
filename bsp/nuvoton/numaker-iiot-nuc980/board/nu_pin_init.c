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

#if defined(BSP_USING_UART1)
    /* UART1: GPF9, GPF10 */
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & 0xFFFFF00FUL) | 0x00000220UL);
#endif
}

#if defined(BSP_USING_EMAC0)
static void nu_pin_emac_init(void)
{
    /* EMAC0 */
    outpw(REG_SYS_GPE_MFPL, 0x11111111UL);
    outpw(REG_SYS_GPE_MFPH, (inpw(REG_SYS_GPE_MFPH) & ~0xFFUL) | 0x11UL);
}
#endif

#if defined(BSP_USING_SDH1)
static void nu_pin_sdh_init(void)
{
    /* SDH1: PF[0, 6] */
    outpw(REG_SYS_GPF_MFPL, (inpw(REG_SYS_GPF_MFPL) & ~0x0FFFFFFFUL) | 0x02222222UL);
}
#endif

#if defined(BSP_USING_QSPI0)
static void nu_pin_qspi_init(void)
{
    /* QSPI0: PD[2, 7] */
    outpw(REG_SYS_GPD_MFPL, (inpw(REG_SYS_GPD_MFPL) & ~0xFFFFFF00UL) | 0x11111100UL);
}
#endif

#if defined(BSP_USING_SPI0)
static void nu_pin_spi_init(void)
{
    /* SPI0: PD[8, 11] */
    outpw(REG_SYS_GPD_MFPH, (inpw(REG_SYS_GPD_MFPH) & ~0x0000FFFFUL) | 0x00001111UL);
}
#endif

#if defined(BSP_USING_I2C)
static void nu_pin_i2c_init(void)
{
#if defined(BSP_USING_I2C0)
    /* I2C0: PA[0, 1] */
    outpw(REG_SYS_GPA_MFPL, (inpw(REG_SYS_GPA_MFPL) & ~0x000000FFUL) | 0x00000033UL);
#endif

#if defined(BSP_USING_I2C1) && !defined(BSP_USING_ADC_TOUCH)
    /* I2C1: PB4, PB6 */
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & ~0x0F0F0000UL) | 0x02020000UL);
#endif

#if defined(BSP_USING_I2C2) && !defined(BSP_USING_ADC_TOUCH)
    /* I2C2: PB5, PB7 */
    outpw(REG_SYS_GPB_MFPL, (inpw(REG_SYS_GPB_MFPL) & ~0xF0F00000UL) | 0x20200000UL);
#endif
}
#endif

#if defined(BSP_USING_PWM0)
static void nu_pin_pwm_init(void)
{
    /* PWM02, PWM03: PF[7, 8] */
    outpw(REG_SYS_GPF_MFPL, (inpw(REG_SYS_GPF_MFPL) & ~0xF0000000UL) | 0x40000000UL);
    outpw(REG_SYS_GPF_MFPH, (inpw(REG_SYS_GPF_MFPH) & ~0x0000000FUL) | 0x00000004UL);
}
#endif

#if defined(BSP_USING_I2S)
static void nu_pin_i2s_init(void)
{
    /* I2S: PA[2, 6] */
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
#if defined(BSP_USING_ADC_TOUCH)
    GPIO_SetMode(PB, BIT4 | BIT5 | BIT6 | BIT7, GPIO_MODE_INPUT);
    GPIO_DISABLE_DIGITAL_PATH(PB, BIT4 | BIT5 | BIT6 | BIT7);
#endif
}
#endif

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
#if defined(BSP_USING_HSUSBD)
    nu_pin_usbd_init();
#endif
}

void nu_pin_deinit(void)
{
}

