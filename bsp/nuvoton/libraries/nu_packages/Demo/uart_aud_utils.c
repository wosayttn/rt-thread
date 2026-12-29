/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(BSP_USING_UART) && defined(RT_USING_SERIAL) && !defined(RT_USING_SERIAL_V2) && \
    (defined(SOC_FAMILY_NUMICRO) || defined(SOC_SERIES_N9H30) || defined(SOC_SERIES_NUC980))

#include "drv_uart.h"
#include <rtdevice.h>
#include <rtthread.h>
#include <stdlib.h>
#include <string.h>

#undef LOG_TAG
#define LOG_TAG                 "uart.aud"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

static struct serial_configure s_sUartConfig = RT_SERIAL_CONFIG_DEFAULT;

static void send_message(rt_device_t serial, rt_uint32_t num)
{
    char txbuf[32];
    rt_uint32_t i;

    for (i = 0U; i < num; i++)
    {
        rt_snprintf(txbuf, sizeof(txbuf), "Hello World - %u!\r\n", (unsigned int)(i + 1U));
        (void)rt_device_write(serial, 0, txbuf, rt_strlen(txbuf));
    }
}

static void uart_aud(int argc, char **argv)
{
    static rt_device_t s_uart_dev = RT_NULL;

    if (argc < 2)
    {
        rt_kprintf("\n");
        rt_kprintf("uart_aud [OPTION] [PARAM]\n");
        rt_kprintf("         probe <dev_name>      Probe uart device by given name\n");
        rt_kprintf("         send [num]            Send [num] times message (default 1)\n");
        return;
    }

    if (strcmp(argv[1], "send") == 0)
    {
        rt_uint32_t num = 1U;

        if (s_uart_dev == RT_NULL)
        {
            LOG_W("Please probe uart device first!");
            return;
        }

        if (argc == 3)
        {
            int parsed = atoi(argv[2]);
            if (parsed > 0)
            {
                num = (rt_uint32_t)parsed;
            }
        }

        send_message(s_uart_dev, num);
        return;
    }

    if ((argc == 3) && (strcmp(argv[1], "probe") == 0))
    {
        rt_device_t new_dev;

        if (rt_strncmp(argv[2], "uart", 4) != 0)
        {
            LOG_E("RS-485 AUD is only supported on 'uart*' devices (got '%s')", argv[2]);
            return;
        }

        new_dev = rt_device_find(argv[2]);
        if (new_dev == RT_NULL)
        {
            LOG_E("Cannot find uart device: %s", argv[2]);
            return;
        }

        if (s_uart_dev != RT_NULL)
        {
            (void)rt_device_close(s_uart_dev);
            s_uart_dev = RT_NULL;
        }

        (void)rt_device_control(new_dev, RT_DEVICE_CTRL_CONFIG, &s_sUartConfig);

        if (rt_device_open(new_dev, RT_DEVICE_FLAG_INT_RX) != RT_EOK)
        {
            LOG_E("Failed to open uart device: %s", argv[2]);
            return;
        }

        nu_uart_set_rs485aud((struct rt_serial_device *)new_dev, RT_FALSE);
        s_uart_dev = new_dev;
        return;
    }

    if (s_uart_dev == RT_NULL)
    {
        LOG_W("Please probe uart device first!");
        return;
    }

    LOG_W("Unknown command, please enter 'uart_aud' to get help information!");
}
MSH_CMD_EXPORT_ALIAS(uart_aud, nu_uart_aud, Nuvoton UART RS-485 AUD utility);

#endif /* defined(BSP_USING_UART) && defined(RT_USING_SERIAL) */
