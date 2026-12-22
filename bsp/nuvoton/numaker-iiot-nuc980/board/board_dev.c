/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>
#include <rtdevice.h>
#include <board.h>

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

#if defined(BOARD_USING_STORAGE_SPINAND) && defined(NU_PKG_USING_SPINAND)

#include "drv_qspi.h"
#include "spinand.h"

struct rt_mtd_nand_device mtd_partitions[MTD_SPINAND_PARTITION_NUM] = {
    [0] = {
        /*nand0: U-boot, env, rtthread*/
        .block_start = 0,
        .block_end = 63,
        .block_total = 64,
    },
    [1] = {
        /*nand1: for filesystem mounting*/
        .block_start = 64,
        .block_end = 1023,
        .block_total = 960,
    },
    [2] = {
        /*nand2: Whole blocks size, overlay*/
        .block_start = 0,
        .block_end = 1023,
        .block_total = 1024,
    }
};

static struct nu_spinand_bus s_spinand_bus;

static int rt_hw_spinand_init(void)
{
    if (nu_qspi_bus_attach_device("qspi0", "qspi01", 4, RT_NULL, RT_NULL) != RT_EOK)
    {
        return -RT_ERROR;
    }

    if (nu_spinand_mtd_register(&s_spinand_bus, "qspi01", mtd_partitions, MTD_SPINAND_PARTITION_NUM, "nand") != RT_EOK)
    {
        return -RT_ERROR;
    }

    return RT_EOK;
}

INIT_COMPONENT_EXPORT(rt_hw_spinand_init);
#endif

#if defined(BSP_USING_ADC_TOUCH) && defined(NU_PKG_USING_ADC_TOUCH)
#include "adc_touch.h"
#if (BSP_LCD_WIDTH == 320) && (BSP_LCD_HEIGHT == 240)
S_CALIBRATION_MATRIX g_sCalMat = { 43, -5839, 21672848, 4193, -11, -747882, 65536 };
#endif
#endif

#if defined(BOARD_USING_LCD_ILI9341) && defined(NU_PKG_USING_ILI9341_SPI)
#include <lcd_ili9341.h>
static int rt_hw_ili9341_port(void)
{
    if (rt_hw_lcd_ili9341_spi_init("spi0", RT_NULL) != RT_EOK)
    {
        return -RT_ERROR;
    }

    if (rt_hw_lcd_ili9341_init() != RT_EOK)
    {
        return -RT_ERROR;
    }

    return RT_EOK;
}
INIT_COMPONENT_EXPORT(rt_hw_ili9341_port);
#endif /* BOARD_USING_LCD_ILI9341 */

#if defined(BOARD_USING_ESP8266)
#include <at_device_esp8266.h>

#define LOG_TAG "at.sample.esp"
#undef DBG_TAG
#undef DBG_LVL
#include <at_log.h>

static struct at_device_esp8266 esp0 = {
    "esp0",        /* esp8266 device name */
    "uart1",       /* esp8266 serial device name */
    "<WIFI_SSID>", /* Wi-Fi SSID (configure for your network) */
    "<WIFI_PASS>", /* Wi-Fi PASSWORD */
    2048           /* Receive buffer length */
};

static int rt_hw_esp8266_port(void)
{
    struct at_device_esp8266 *esp8266 = &esp0;

    return at_device_register(&(esp8266->device),
                              esp8266->device_name,
                              esp8266->client_name,
                              AT_DEVICE_CLASS_ESP8266,
                              (void *)esp8266);
}
INIT_APP_EXPORT(rt_hw_esp8266_port);
#endif /* BOARD_USING_ESP8266 */

#if defined(BOARD_USING_NAU8822) && defined(NU_PKG_USING_NAU8822)
#include <acodec_nau8822.h>
static S_NU_NAU8822_CONFIG codec_config = {
    .i2c_bus_name = "i2c0",
    .i2s_bus_name = "sound0",
    .pin_phonejack_en = 0,
    .pin_phonejack_det = 0,
};

static int rt_hw_nau8822_port(void)
{
    if (nu_hw_nau8822_init(&codec_config) != RT_EOK)
    {
        return -RT_ERROR;
    }

    return RT_EOK;
}
INIT_COMPONENT_EXPORT(rt_hw_nau8822_port);
#endif /* BOARD_USING_NAU8822 */

#if defined(BOARD_USING_MAX31875) && defined(NU_PKG_USING_MAX31875)
#include <sensor_max31875.h>
static int rt_hw_max31875_port(void)
{
    struct rt_sensor_config cfg = { 0 };

    cfg.intf.dev_name = "i2c1";
    cfg.intf.arg = (void *)0x48;

    return rt_hw_max31875_init("max31875", &cfg);
}
INIT_COMPONENT_EXPORT(rt_hw_max31875_port);
#endif /* BOARD_USING_MAX31875 */

