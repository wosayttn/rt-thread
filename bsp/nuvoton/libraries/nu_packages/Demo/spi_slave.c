/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtconfig.h>

#if defined(RT_USING_SPI) && defined(BSP_USING_SPI0) && defined(BSP_USING_SPI1)

#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>

#undef LOG_TAG
#define LOG_TAG                         "spi.echo"
#define DBG_TAG                         LOG_TAG
#include "drv_log.h"

#define UTEST_SPI0_DEVNAME              "spi0"
#define UTEST_SPI0SLAVE_DEVNAME         UTEST_SPI0_DEVNAME "2"
#define UTEST_SPI1_DEVNAME              "spi1"
#define UTEST_SPI1SLAVE_DEVNAME         UTEST_SPI1_DEVNAME "2"

#define UTEST_SPI_CLOCK_MAX_HZ          (24U * 1000000U)
#define UTEST_SPI_CLOCK_MAX_DATA_WIDTH  (32U)
#define UTEST_SPI_BUF_LENGTH            (32U)

#if defined(RT_ALIGN_SIZE) && (RT_ALIGN_SIZE > 64)
#define SPI_ECHO_DMA_ALIGN              ((rt_size_t)RT_ALIGN_SIZE)
#else
#define SPI_ECHO_DMA_ALIGN              (64U)
#endif

static struct rt_spi_device s_spi0_device;
static struct rt_spi_device s_spi1_device;
static volatile rt_bool_t   s_spi_echo_running  = RT_FALSE;
static volatile rt_bool_t   s_spi_echo_stop_req = RT_FALSE;

static void spi_echo_slave_worker(void *parameter)
{
    struct rt_spi_device *spi_dev;
    struct rt_spi_message msg;
    struct rt_spi_configuration cfg =
    {
        .mode       = RT_SPI_SLAVE | RT_SPI_MODE_0 | RT_SPI_MSB,
        .data_width = UTEST_SPI_CLOCK_MAX_DATA_WIDTH,
        .max_hz     = UTEST_SPI_CLOCK_MAX_HZ,
    };
    uint8_t *pu8TxBuf = RT_NULL;
    uint8_t *pu8RxBuf = RT_NULL;
    rt_size_t alloc_bytes = RT_ALIGN(UTEST_SPI_BUF_LENGTH, SPI_ECHO_DMA_ALIGN);

    RT_UNUSED(parameter);

    if (rt_device_find(UTEST_SPI1SLAVE_DEVNAME) == RT_NULL)
    {
        rt_err_t attach_ret = rt_spi_bus_attach_device(&s_spi1_device,
                                                       UTEST_SPI1SLAVE_DEVNAME,
                                                       UTEST_SPI1_DEVNAME,
                                                       RT_NULL);
        if (attach_ret != RT_EOK)
        {
            LOG_E("Failed to attach %s on %s (%d)",
                  UTEST_SPI1SLAVE_DEVNAME,
                  UTEST_SPI1_DEVNAME,
                  (int)attach_ret);
            goto exit_spi_echo_slave_worker;
        }
    }

    spi_dev = (struct rt_spi_device *)rt_device_find(UTEST_SPI1SLAVE_DEVNAME);
    if (spi_dev == RT_NULL)
    {
        LOG_E("Cannot find %s", UTEST_SPI1SLAVE_DEVNAME);
        goto exit_spi_echo_slave_worker;
    }

    if (rt_spi_configure(spi_dev, &cfg) != RT_EOK)
    {
        LOG_E("Cannot configure %s", UTEST_SPI1SLAVE_DEVNAME);
        goto exit_spi_echo_slave_worker;
    }

    pu8TxBuf = (uint8_t *)rt_malloc_align(alloc_bytes, SPI_ECHO_DMA_ALIGN);
    if (pu8TxBuf == RT_NULL)
    {
        LOG_E("Failed to allocate aligned TX buffer");
        goto exit_spi_echo_slave_worker;
    }

    pu8RxBuf = (uint8_t *)rt_malloc_align(alloc_bytes, SPI_ECHO_DMA_ALIGN);
    if (pu8RxBuf == RT_NULL)
    {
        LOG_E("Failed to allocate aligned RX buffer");
        goto exit_spi_echo_slave_worker;
    }

    rt_memset(pu8TxBuf, 0xA5, alloc_bytes);
    rt_memset(pu8RxBuf, 0xA5, alloc_bytes);

    msg.send_buf   = pu8TxBuf;
    msg.recv_buf   = pu8RxBuf;
    msg.length     = UTEST_SPI_BUF_LENGTH;
    msg.cs_take    = 1;
    msg.cs_release = 1;
    msg.next       = RT_NULL;

    while (!s_spi_echo_stop_req)
    {
        (void)rt_spi_transfer_message(spi_dev, &msg);
        if (s_spi_echo_stop_req)
        {
            break;
        }
        rt_memcpy(pu8TxBuf, pu8RxBuf, UTEST_SPI_BUF_LENGTH);
    }

exit_spi_echo_slave_worker:
    if (pu8TxBuf != RT_NULL)
    {
        rt_free_align(pu8TxBuf);
    }
    if (pu8RxBuf != RT_NULL)
    {
        rt_free_align(pu8RxBuf);
    }

    {
        rt_base_t level = rt_hw_interrupt_disable();
        s_spi_echo_running  = RT_FALSE;
        s_spi_echo_stop_req = RT_FALSE;
        rt_hw_interrupt_enable(level);
    }
    LOG_I("SPI slave echo worker exited");
}

static int spi_echo_start(int argc, char **argv)
{
    rt_base_t level;
    rt_thread_t thread;

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    level = rt_hw_interrupt_disable();
    if (s_spi_echo_running)
    {
        rt_hw_interrupt_enable(level);
        LOG_W("SPI slave echo worker is already running");
        return -1;
    }
    s_spi_echo_running  = RT_TRUE;
    s_spi_echo_stop_req = RT_FALSE;
    rt_hw_interrupt_enable(level);

    thread = rt_thread_create("spi_rx", spi_echo_slave_worker, RT_NULL, 4096, 5, 10);
    if (thread == RT_NULL)
    {
        level = rt_hw_interrupt_disable();
        s_spi_echo_running = RT_FALSE;
        rt_hw_interrupt_enable(level);
        LOG_E("Failed to create SPI slave echo worker");
        return -1;
    }

    (void)rt_thread_startup(thread);
    LOG_I("SPI slave echo worker started");
    return 0;
}
MSH_CMD_EXPORT_ALIAS(spi_echo_start, nu_spi_echo_start, start SPI1 slave echo worker);
MSH_CMD_EXPORT_ALIAS(spi_echo_start, nu_test_spi_slave, start SPI1 slave echo worker);

static int spi_echo_stop(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (!s_spi_echo_running)
    {
        LOG_I("SPI slave echo worker is not running");
        return 0;
    }

    s_spi_echo_stop_req = RT_TRUE;
    LOG_I("Stop requested for SPI slave echo worker (completes after next transfer)");
    return 0;
}
MSH_CMD_EXPORT_ALIAS(spi_echo_stop, nu_spi_echo_stop, request SPI1 slave echo worker to stop);

static int test_spi_master(int argc, char **argv)
{
    struct rt_spi_device *spi_dev;
    struct rt_spi_message msg[2];
    struct rt_spi_configuration cfg =
    {
        .mode       = RT_SPI_MASTER | RT_SPI_MODE_0 | RT_SPI_MSB,
        .data_width = UTEST_SPI_CLOCK_MAX_DATA_WIDTH,
        .max_hz     = UTEST_SPI_CLOCK_MAX_HZ,
    };
    uint8_t *pu8TxBuf     = RT_NULL;
    uint8_t *pu8RxBuf     = RT_NULL;
    rt_size_t alloc_bytes = RT_ALIGN(UTEST_SPI_BUF_LENGTH, SPI_ECHO_DMA_ALIGN);
    uint32_t i;
    int rc                = -1;

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    if (rt_device_find(UTEST_SPI0SLAVE_DEVNAME) == RT_NULL)
    {
        rt_err_t attach_ret = rt_spi_bus_attach_device(&s_spi0_device,
                                                       UTEST_SPI0SLAVE_DEVNAME,
                                                       UTEST_SPI0_DEVNAME,
                                                       RT_NULL);
        if (attach_ret != RT_EOK)
        {
            LOG_E("Failed to attach %s on %s (%d)",
                  UTEST_SPI0SLAVE_DEVNAME,
                  UTEST_SPI0_DEVNAME,
                  (int)attach_ret);
            return -1;
        }
    }

    spi_dev = (struct rt_spi_device *)rt_device_find(UTEST_SPI0SLAVE_DEVNAME);
    if (spi_dev == RT_NULL)
    {
        LOG_E("Cannot find %s", UTEST_SPI0SLAVE_DEVNAME);
        return -1;
    }

    if (rt_spi_configure(spi_dev, &cfg) != RT_EOK)
    {
        LOG_E("Cannot configure %s", UTEST_SPI0SLAVE_DEVNAME);
        return -1;
    }

    pu8TxBuf = (uint8_t *)rt_malloc_align(alloc_bytes, SPI_ECHO_DMA_ALIGN);
    if (pu8TxBuf == RT_NULL)
    {
        LOG_E("Failed to allocate aligned TX buffer");
        goto exit_test_spi_master;
    }

    pu8RxBuf = (uint8_t *)rt_malloc_align(alloc_bytes, SPI_ECHO_DMA_ALIGN);
    if (pu8RxBuf == RT_NULL)
    {
        LOG_E("Failed to allocate aligned RX buffer");
        goto exit_test_spi_master;
    }

    rt_memset(pu8TxBuf, 0, alloc_bytes);
    rt_memset(pu8RxBuf, 0, alloc_bytes);

    for (i = 0U; i < UTEST_SPI_BUF_LENGTH; i++)
    {
        pu8TxBuf[i] = (uint8_t)(i & 0xFFU);
    }

    msg[0].send_buf   = pu8TxBuf;
    msg[0].recv_buf   = pu8RxBuf;
    msg[0].length     = UTEST_SPI_BUF_LENGTH;
    msg[0].cs_take    = 1;
    msg[0].cs_release = 1;
    msg[0].next       = RT_NULL;
    (void)rt_spi_transfer_message(spi_dev, &msg[0]);

    LOG_HEX("1st_W", 16, pu8TxBuf, UTEST_SPI_BUF_LENGTH);
    LOG_HEX("1st_R", 16, pu8RxBuf, UTEST_SPI_BUF_LENGTH);

    msg[1].send_buf   = RT_NULL;
    msg[1].recv_buf   = pu8RxBuf;
    msg[1].length     = UTEST_SPI_BUF_LENGTH;
    msg[1].cs_take    = 1;
    msg[1].cs_release = 1;
    msg[1].next       = RT_NULL;
    (void)rt_spi_transfer_message(spi_dev, &msg[1]);

    LOG_HEX("2nd_R", 16, pu8RxBuf, UTEST_SPI_BUF_LENGTH);
    rc = 0;

exit_test_spi_master:
    if (pu8TxBuf != RT_NULL)
    {
        rt_free_align(pu8TxBuf);
    }
    if (pu8RxBuf != RT_NULL)
    {
        rt_free_align(pu8RxBuf);
    }

    return rc;
}
MSH_CMD_EXPORT_ALIAS(test_spi_master, nu_test_spi_master, SPI0 master echo test command);

#endif /* defined(RT_USING_SPI) && defined(BSP_USING_SPI0) && defined(BSP_USING_SPI1) */
