/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>
#include <rtdevice.h>
#include <rthw.h>
#include "board.h"

#if defined(BOARD_USING_QSPI_FLASH)
#include "qspinor.h"

#if !defined(FAL_USING_NOR_FLASH_DEV_NAME)
#define FAL_USING_NOR_FLASH_DEV_NAME "norflash0"
#endif

static int rt_hw_spiflash_init(void)
{
    if (nu_qspi_bus_attach_device("qspi0", "qspi01", 4, SpiFlash_EnterQspiMode, SpiFlash_ExitQspiMode) != RT_EOK)
    {
        return -RT_ERROR;
    }

#if defined(RT_USING_SFUD)
    if (rt_sfud_flash_probe(FAL_USING_NOR_FLASH_DEV_NAME, "qspi01") == RT_NULL)
    {
        return -RT_ERROR;
    }
#endif
    return RT_EOK;
}
INIT_COMPONENT_EXPORT(rt_hw_spiflash_init);
#endif /* BOARD_USING_QSPI_FLASH */

#if defined(BOARD_USING_NAU8822) && defined(NU_PKG_USING_NAU8822)
#include <acodec_nau8822.h>
static S_NU_NAU8822_CONFIG s_codec_cfg = {
    .i2c_bus_name = "i2c0",
    .i2s_bus_name = "sound0",
    .pin_phonejack_en = -1,
    .pin_phonejack_det = -1,
};

static int rt_hw_nau8822_port(void)
{
    rt_err_t ret = nu_hw_nau8822_init(&s_codec_cfg);

    return (int)ret;
}
INIT_COMPONENT_EXPORT(rt_hw_nau8822_port);
#endif /* BOARD_USING_NAU8822 */

#if defined(NU_PKG_USING_TPC_GT911) && defined(BOARD_USING_GT911)
#include "drv_gpio.h"
#include "tpc_gt911.h"

#define GT911_RST_PIN NU_GET_PININDEX(NU_PI, 11)
#define GT911_IRQ_PIN NU_GET_PININDEX(NU_PI, 1)

extern int tpc_sample(const char *name);
static int rt_hw_gt911_port(void)
{
    struct rt_touch_config cfg = { 0 };
    static rt_uint8_t rst_pin = GT911_RST_PIN;

    cfg.dev_name = "i2c0";
    cfg.irq_pin.pin = GT911_IRQ_PIN;
    cfg.irq_pin.mode = PIN_MODE_INPUT_PULLDOWN;
    cfg.user_data = &rst_pin;

    if (rt_hw_gt911_init("gt911", &cfg) != RT_EOK)
    {
        return -RT_ERROR;
    }

    return tpc_sample("gt911");
}
INIT_ENV_EXPORT(rt_hw_gt911_port);
#endif /* if defined(NU_PKG_USING_TPC_GT911) && defined(BOARD_USING_GT911) */

#if defined(NU_PKG_USING_TPC_FT5446) && defined(BOARD_USING_FT5446)
#include "drv_gpio.h"
#include "tpc_ft5446.h"

#define FT5446_RST_PIN NU_GET_PININDEX(NU_PI, 11)
#define FT5446_IRQ_PIN NU_GET_PININDEX(NU_PI, 1)

extern int tpc_sample(const char *name);
static int rt_hw_ft5446_port(void)
{
    struct rt_touch_config cfg = { 0 };
    static rt_uint8_t rst_pin = FT5446_RST_PIN;

    cfg.dev_name = "i2c0";
    cfg.irq_pin.pin = FT5446_IRQ_PIN;
    cfg.irq_pin.mode = PIN_MODE_INPUT;
    cfg.user_data = &rst_pin;

    if (rt_hw_ft5446_init("ft5446", &cfg) != RT_EOK)
    {
        return -RT_ERROR;
    }

    return tpc_sample("ft5446");
}
INIT_ENV_EXPORT(rt_hw_ft5446_port);
#endif /* if defined(NU_PKG_USING_TPC_FT5446) && defined(BOARD_USING_FT5446) */

#if defined(BOARD_USING_BUZZER)

#define BUZZER_PWM_DEV_NAME    "pwm0"
#define BUZZER_PWM_DEV_CHANNEL (3)

static void play_ring_tone(void)
{
    struct rt_device_pwm *pwm_dev;
    rt_uint32_t period = 1000;
    rt_uint32_t i, j;

    if ((pwm_dev = (struct rt_device_pwm *)rt_device_find(BUZZER_PWM_DEV_NAME)) != RT_NULL)
    {
        rt_pwm_set(pwm_dev, BUZZER_PWM_DEV_CHANNEL, period, period);
        rt_pwm_enable(pwm_dev, BUZZER_PWM_DEV_CHANNEL);

        for (j = 0; j < 3; j++)
        {
            for (i = 0; i < 10; i++)
            {
                rt_pwm_set(pwm_dev, BUZZER_PWM_DEV_CHANNEL, period, period);
                rt_thread_mdelay(50);

                rt_pwm_set(pwm_dev, BUZZER_PWM_DEV_CHANNEL, period, period / 2);
                rt_thread_mdelay(50);
            }

            /* Mute 2 seconds */
            rt_pwm_set(pwm_dev, BUZZER_PWM_DEV_CHANNEL, period, period);
            rt_thread_mdelay(2000);
        }
        rt_pwm_disable(pwm_dev, BUZZER_PWM_DEV_CHANNEL);
    }
    else
    {
        rt_kprintf("Can't find %s\n", BUZZER_PWM_DEV_NAME);
    }
}

#ifdef FINSH_USING_MSH
static int buzzer_test(void)
{
    play_ring_tone();
    return RT_EOK;
}
MSH_CMD_EXPORT_ALIAS(buzzer_test, nu_buzzer_test, Buzzer - Play ring tone);
#endif
#endif /* BOARD_USING_BUZZER */

#if defined(BOARD_USING_LCM)
#if defined(RT_USING_PIN)
#include <drv_gpio.h>

/* NuMaker-HMI-N9H31: PI11 = LCD_RST (active-low reset) */
#define LCM_RST_PIN NU_GET_PININDEX(NU_PI, 11)
#endif

/* NuMaker-HMI-N9H31: PH2 = PWM2_GPH2 (LCD_PWM) */
#define LCM_PWM_DEV_NAME  "pwm0"
#define LCM_PWM_CHANNEL   (2)
#define LCM_PH2_MFP_MASK  (0x00000F00UL)
#define LCM_PH2_MFP_PWM2  (0x00000D00UL)

void nu_lcd_backlight_on(void)
{
    rt_base_t level;
#if defined(RT_USING_PIN) && !defined(BOARD_USING_GT911) && !defined(BOARD_USING_FT5446)
    rt_pin_mode(LCM_RST_PIN, PIN_MODE_OUTPUT);
    rt_pin_write(LCM_RST_PIN, PIN_HIGH);
#endif

#if defined(RT_USING_PWM)
    struct rt_device_pwm *pwm_dev;

    if ((pwm_dev = (struct rt_device_pwm *)rt_device_find(LCM_PWM_DEV_NAME)) != RT_NULL)
    {
        if ((rt_pwm_set(pwm_dev, LCM_PWM_CHANNEL, 100000, 80000) == RT_EOK) &&
            (rt_pwm_enable(pwm_dev, LCM_PWM_CHANNEL) == RT_EOK))
        {
            /* Switch PH2 from GPIO LOW to PWM2 output only after PWM is active */
            level = rt_hw_interrupt_disable();
            outpw(REG_SYS_GPH_MFPL, (inpw(REG_SYS_GPH_MFPL) & ~LCM_PH2_MFP_MASK) | LCM_PH2_MFP_PWM2);
            rt_hw_interrupt_enable(level);
        }
    }
    else
    {
        rt_kprintf("Can't find %s\n", LCM_PWM_DEV_NAME);
    }
#else
    level = rt_hw_interrupt_disable();
    GPIO_SetBit(GPIOH, BIT2);
    GPIO_OpenBit(GPIOH, BIT2, DIR_OUTPUT, NO_PULL_UP);
    outpw(REG_SYS_GPH_MFPL, inpw(REG_SYS_GPH_MFPL) & ~LCM_PH2_MFP_MASK);
    rt_hw_interrupt_enable(level);
#endif
}

void nu_lcd_backlight_off(void)
{
    rt_base_t level;

    /* Switch PH2 to GPIO Output LOW before disabling PWM2 (disabled PWM idles HIGH) */
    level = rt_hw_interrupt_disable();
    GPIO_ClrBit(GPIOH, BIT2);
    GPIO_OpenBit(GPIOH, BIT2, DIR_OUTPUT, NO_PULL_UP);
    outpw(REG_SYS_GPH_MFPL, inpw(REG_SYS_GPH_MFPL) & ~LCM_PH2_MFP_MASK);
    rt_hw_interrupt_enable(level);

#if defined(RT_USING_PWM)
    {
        struct rt_device_pwm *pwm_dev;

        if ((pwm_dev = (struct rt_device_pwm *)rt_device_find(LCM_PWM_DEV_NAME)) != RT_NULL)
        {
            rt_pwm_disable(pwm_dev, LCM_PWM_CHANNEL);
        }
        else
        {
            rt_kprintf("Can't find %s\n", LCM_PWM_DEV_NAME);
        }
    }
#endif
}

static int rt_hw_lcm_port(void)
{
    nu_lcd_backlight_off();
#if defined(RT_USING_PIN)
    rt_pin_mode(LCM_RST_PIN, PIN_MODE_OUTPUT);
    rt_pin_write(LCM_RST_PIN, PIN_HIGH);
#endif
    return RT_EOK;
}
INIT_COMPONENT_EXPORT(rt_hw_lcm_port);
#endif /* BOARD_USING_LCM */

#if defined(BOARD_USING_RS485) && defined(BSP_USING_UART) && defined(FINSH_USING_MSH)

#include <drv_uart.h>

static int test_rs485(int argc, char **argv)
{
    rt_device_t serial;
    char txbuf[16];
    rt_err_t ret;
    rt_ssize_t written;
    rt_size_t str_len;

    if (argc < 2)
    {
        rt_kprintf("Usage: test_rs485 <uart_dev>\n");
        return -RT_EINVAL;
    }

    serial = rt_device_find(argv[1]);
    if (serial == RT_NULL)
    {
        rt_kprintf("Can't find %s. EXIT.\n", argv[1]);
        return -RT_ERROR;
    }

    if ((serial->type != RT_Device_Class_Char) || (rt_strncmp(argv[1], "uart", 4) != 0))
    {
        rt_kprintf("%s is not a UART device.\n", argv[1]);
        return -RT_EINVAL;
    }

    /* Interrupt RX */
    ret = rt_device_open(serial, RT_DEVICE_FLAG_INT_RX);
    if (ret != RT_EOK)
    {
        rt_kprintf("Failed to open %s (%d).\n", argv[1], ret);
        return (int)ret;
    }

    /* Nuvoton private command */
    nu_uart_set_rs485aud((struct rt_serial_device *)serial, RT_FALSE);

    rt_snprintf(&txbuf[0], sizeof(txbuf), "Hello World!\r\n");
    str_len = rt_strlen(txbuf);

    /* Say Hello */
    written = rt_device_write(serial, 0, &txbuf[0], str_len);
    rt_device_close(serial);

    if (written != (rt_ssize_t)str_len)
    {
        rt_kprintf("Write failed (%d/%u).\n", (int)written, (unsigned int)str_len);
        return -RT_ERROR;
    }

    return RT_EOK;
}
MSH_CMD_EXPORT_ALIAS(test_rs485, nu_test_rs485, test rs485 communication);

#endif /* defined(BOARD_USING_RS485) && defined(BSP_USING_UART) && defined(FINSH_USING_MSH) */

