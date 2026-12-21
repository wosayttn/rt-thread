/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>
#include <rtdevice.h>

#if defined(BOARD_USING_STORAGE_SPIFLASH)
#if defined(RT_USING_SFUD)
#include "dev_spi_flash.h"
#include "dev_spi_flash_sfud.h"
#endif

#include "drv_qspi.h"

#ifndef FAL_USING_NOR_FLASH_DEV_NAME
#define FAL_USING_NOR_FLASH_DEV_NAME "norflash0"
#endif

static int rt_hw_spiflash_init(void)
{
    /* NuMaker-RTU-NUC980 wires QSPI0 in 2-wire Dual mode (PD[2..5]); do not enable QE bit */
    if (nu_qspi_bus_attach_device("qspi0", "qspi01", 2, RT_NULL, RT_NULL) != RT_EOK)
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
#endif

#if defined(BOARD_USING_UART8_RS485) && defined(FINSH_USING_MSH)

#include <drv_uart.h>

#define NU_UART_DEVNAME "uart8"

static int test_rs485(int argc, char **argv)
{
    rt_device_t serial;
    char txbuf[16];
    rt_err_t ret;
    rt_ssize_t written;
    int str_len;

    (void)argc;
    (void)argv;

    serial = rt_device_find(NU_UART_DEVNAME);
    if (!serial)
    {
        rt_kprintf("Can't find %s. EXIT.\n", NU_UART_DEVNAME);
        return -1;
    }

    /* Interrupt RX */
    ret = rt_device_open(serial, RT_DEVICE_FLAG_INT_RX);
    if (ret != RT_EOK)
    {
        rt_kprintf("Failed to open %s (%d).\n", NU_UART_DEVNAME, ret);
        return -1;
    }

    /* Nuvoton private command */
    nu_uart_set_rs485aud((struct rt_serial_device *)serial, RT_FALSE);

    rt_snprintf(&txbuf[0], sizeof(txbuf), "Hello World!\r\n");
    str_len = (int)rt_strlen(txbuf);

    /* Say Hello */
    written = rt_device_write(serial, 0, &txbuf[0], str_len);
    rt_device_close(serial);

    if (written != str_len)
    {
        rt_kprintf("Write failed (%d/%d).\n", (int)written, str_len);
        return -1;
    }

    return 0;
}
MSH_CMD_EXPORT(test_rs485, test rs485 communication);

#endif /* defined(BOARD_USING_UART8_RS485) && defined(FINSH_USING_MSH) */

