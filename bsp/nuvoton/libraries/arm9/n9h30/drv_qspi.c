/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"
#include "drv_qspi.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.qspi"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* Private define ---------------------------------------------------------------*/

/* fsclk = fpclk / ((div+1)*2), but div=1 is suggested. */
#define DEF_SPI_MAX_SPEED (SPI_INPUT_CLOCK / 2)

enum
{
    QSPI_START = -1,
#if defined(BSP_USING_QSPI0)
    QSPI0_IDX,
#endif
#if defined(BSP_USING_QSPI1)
    QSPI1_IDX,
#endif
    QSPI_CNT
};

/* Private typedef --------------------------------------------------------------*/
struct nu_qspi
{
    struct rt_spi_bus dev;
    char *name;
    uint32_t idx;

    E_SYS_IPRST rstidx;
    E_SYS_IPCLK clkidx;
    uint32_t dummy;

    struct rt_qspi_configuration configuration;
};
typedef struct nu_qspi *nu_qspi_t;

/* Private functions ------------------------------------------------------------*/
static void nu_qspi_transmission_with_poll(struct nu_qspi *spi_bus,
                                           uint8_t *send_addr, uint8_t *recv_addr, int length, uint8_t bytes_per_word);
static int nu_qspi_register_bus(struct nu_qspi *spi_bus, const char *name);
static rt_ssize_t nu_qspi_bus_xfer(struct rt_spi_device *device, struct rt_spi_message *message);
static rt_err_t nu_qspi_bus_configure(struct rt_spi_device *device, struct rt_spi_configuration *configuration);

/* Public functions -------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
static const struct rt_spi_ops nu_qspi_poll_ops = {
    .configure = nu_qspi_bus_configure,
    .xfer = nu_qspi_bus_xfer,
};

static struct nu_qspi nu_qspi_arr[] = {
#if defined(BSP_USING_QSPI0)
    {
        .name = "qspi0",
        .idx = 0,
        .rstidx = SPI0RST,
        .clkidx = SPI0CKEN,
    },
#endif
#if defined(BSP_USING_QSPI1)
    {
        .name = "qspi1",
        .idx = 1,
        .rstidx = SPI1RST,
        .clkidx = SPI1CKEN,
    },
#endif
}; /* nu_qspi */

static rt_err_t nu_qspi_bus_configure(struct rt_spi_device *device,
                                      struct rt_spi_configuration *configuration)
{
    struct nu_qspi *qspi_bus;
    struct rt_qspi_configuration *qspi_cfg;
    struct rt_spi_configuration *cfg;
    uint32_t u32SPIMode;
    uint32_t u32SPISpeed;
    rt_err_t ret = RT_EOK;

    RT_ASSERT(device != RT_NULL);
    RT_ASSERT(configuration != RT_NULL);

    qspi_bus = (struct nu_qspi *)device->bus;

    /* rt_qspi_configure() stores settings in rt_qspi_device.config.parent, while
       rt_spi_configure() stores them in the passed configuration parameter. */
    qspi_cfg = &((struct rt_qspi_device *)device)->config;
    cfg = (qspi_cfg->parent.data_width != 0) ? &qspi_cfg->parent : configuration;

    /* Check mode */
    switch (cfg->mode & RT_SPI_MODE_3)
    {
    case RT_SPI_MODE_0:
        u32SPIMode = SPI_MODE_0;
        break;
    case RT_SPI_MODE_1:
        u32SPIMode = SPI_MODE_1;
        break;
    case RT_SPI_MODE_2:
        u32SPIMode = SPI_MODE_2;
        break;
    case RT_SPI_MODE_3:
        u32SPIMode = SPI_MODE_3;
        break;
    default:
        ret = -RT_EIO;
        goto exit_nu_qspi_bus_configure;
    }

    /* Check data width */
    if (!(cfg->data_width == 8 ||
          cfg->data_width == 16 ||
          cfg->data_width == 24 ||
          cfg->data_width == 32))
    {
        ret = -RT_EINVAL;
        goto exit_nu_qspi_bus_configure;
    }

    /* Need to initialize new configuration? */
    if (rt_memcmp(cfg, &qspi_bus->configuration.parent, sizeof(*cfg)) != 0)
    {
        uint32_t u32BitLen = (cfg->data_width == 32) ? 0U : (uint32_t)cfg->data_width;
        uint32_t u32SpeedLimit = ((SPI_INPUT_CLOCK / 2U) > 37500000U) ? (SPI_INPUT_CLOCK / 4U) : DEF_SPI_MAX_SPEED;

        rt_memcpy(&qspi_bus->configuration.parent, cfg, sizeof(*cfg));

        /* Set mode */
        spiIoctl(qspi_bus->idx, SPI_IOC_SET_MODE, (uint32_t)u32SPIMode, 0);

        /* Set data width (0 encodes 32-bit in N9H30 SPI_CNTRL) */
        spiIoctl(qspi_bus->idx, SPI_IOC_SET_TX_BITLEN, u32BitLen, 0);

        /* Set speed (clamp to hardware max and reject 0 Hz) */
        u32SPISpeed = (cfg->max_hz > 0U) ? cfg->max_hz : u32SpeedLimit;
        if (u32SPISpeed > u32SpeedLimit)
        {
            u32SPISpeed = u32SpeedLimit;
        }

        u32SPISpeed = spiIoctl(qspi_bus->idx, SPI_IOC_SET_SPEED, u32SPISpeed, 0);
        LOG_I("Actual=%dHz, Prefer=%dHz", u32SPISpeed, cfg->max_hz);

        /* Disable auto-select */
        spiIoctl(qspi_bus->idx, SPI_IOC_SET_AUTOSS, SPI_DISABLE_AUTOSS, 0);

        if (cfg->mode & RT_SPI_CS_HIGH)
        {
            /* Set CS pin to LOW */
            spiIoctl(qspi_bus->idx, SPI_IOC_SET_SS_ACTIVE_LEVEL, SPI_SS_ACTIVE_HIGH, 0);
        }
        else
        {
            /* Set CS pin to HIGH */
            spiIoctl(qspi_bus->idx, SPI_IOC_SET_SS_ACTIVE_LEVEL, SPI_SS_ACTIVE_LOW, 0);
        }

        if (cfg->mode & RT_SPI_MSB)
        {
            /* Set sequence to MSB first */
            spiIoctl(qspi_bus->idx, SPI_IOC_SET_LSB_MSB, SPI_MSB, 0);
        }
        else
        {
            /* Set sequence to LSB first */
            spiIoctl(qspi_bus->idx, SPI_IOC_SET_LSB_MSB, SPI_LSB, 0);
        }
    }

exit_nu_qspi_bus_configure:

    return ret;
}

static int nu_qspi_read(uint32_t idx, uint32_t buf_id, uint8_t *recv_addr, uint8_t bytes_per_word)
{
    uint32_t val;

    // Read data from SPI RX FIFO
    switch (bytes_per_word)
    {
    case 4:
        val = spiRead(idx, buf_id);
        nu_set32_le(recv_addr, val);
        break;
    case 3:
        val = spiRead(idx, buf_id);
        nu_set24_le(recv_addr, val);
        break;
    case 2:
        val = spiRead(idx, buf_id);
        nu_set16_le(recv_addr, val);
        break;
    case 1:
        *recv_addr = spiRead(idx, buf_id);
        break;
    default:
        LOG_E("Data length is not supported.\n");
        return 0;
    }
    return bytes_per_word;
}

static int nu_qspi_write(uint32_t idx, uint32_t buf_id, const uint8_t *send_addr, uint8_t bytes_per_word)
{
    // Input data to SPI TX
    switch (bytes_per_word)
    {
    case 4:
        spiWrite(idx, buf_id, nu_get32_le(send_addr));
        break;
    case 3:
        spiWrite(idx, buf_id, nu_get24_le(send_addr));
        break;
    case 2:
        spiWrite(idx, buf_id, nu_get16_le(send_addr));
        break;
    case 1:
        spiWrite(idx, buf_id, *((uint8_t *)send_addr));
        break;
    default:
        LOG_E("Data length is not supported.\n");
        return 0;
    }
    return bytes_per_word;
}

/**
 * @brief SPI bus polling
 * @param dev : The pointer of the specified SPI module.
 * @param send_addr : Source address
 * @param recv_addr : Destination address
 * @param length    : Data length
 */
static void nu_qspi_transmission_with_poll(struct nu_qspi *spi_bus,
                                           uint8_t *send_addr, uint8_t *recv_addr, int length, uint8_t bytes_per_word)
{
    uint32_t idx = spi_bus->idx;
    int trans_num = length / bytes_per_word;

    while (trans_num > 0)
    {
        int i;

        uint32_t u32TxNum = (trans_num > 4) ? 4 : trans_num;

        for (i = 0; i < u32TxNum; i++)
        {
            /* Write TX data into TX-buffer */
            if ((send_addr != RT_NULL))
            {
                send_addr += nu_qspi_write(idx, i, (const uint8_t *)send_addr, bytes_per_word);
            }
            else /* read-only */
            {
                spi_bus->dummy = 0;
                nu_qspi_write(idx, i, (const uint8_t *)&spi_bus->dummy, bytes_per_word);
            }
        }

        /* Set TX transacation number */
        spiIoctl(idx, SPI_IOC_SET_TX_NUM, u32TxNum - 1, 0);

        /* Trigger SPI communication. */
        spiIoctl(idx, SPI_IOC_TRIGGER, 0, 0);

        /* Wait it done. */
        while (spiGetBusyStatus(idx))
        {
        };

        /* Read data from RX-buffer */
        if ((recv_addr != RT_NULL))
        {
            for (i = 0; i < u32TxNum; i++)
            {
                recv_addr += nu_qspi_read(idx, i, recv_addr, bytes_per_word);
            }
        }

        trans_num -= u32TxNum;
    }
}

static void nu_qspi_transfer(struct nu_qspi *spi_bus, uint8_t *tx, uint8_t *rx, int length, uint8_t bytes_per_word)
{
    RT_ASSERT(spi_bus != RT_NULL);
    nu_qspi_transmission_with_poll(spi_bus, tx, rx, length, bytes_per_word);
}

static int nu_qspi_mode_config(struct nu_qspi *spi_bus, rt_uint8_t *tx, rt_uint8_t *rx, int qspi_lines)
{
    uint32_t idx = spi_bus->idx;
    if (qspi_lines > 1)
    {
        if (tx)
        {
            switch (qspi_lines)
            {
            case 2:
                spiIoctl(idx, SPI_IOC_SET_DUAL_QUAD_MODE, SPI_DUAL_MODE, 0);
                break;
            case 4:
                spiIoctl(idx, SPI_IOC_SET_DUAL_QUAD_MODE, SPI_QUAD_MODE, 0);
                break;
            default:
                LOG_E("Data line is not supported.");
                return -1;
            }
            spiIoctl(idx, SPI_IOC_SET_DUAL_QUAD_DIR, SPI_DUAL_QUAD_OUTPUT, 0);
        }
        else if (rx)
        {
            switch (qspi_lines)
            {
            case 2:
                spiIoctl(idx, SPI_IOC_SET_DUAL_QUAD_MODE, SPI_DUAL_MODE, 0);
                break;
            case 4:
                spiIoctl(idx, SPI_IOC_SET_DUAL_QUAD_MODE, SPI_QUAD_MODE, 0);
                break;
            default:
                LOG_E("Data line is not supported.");
                return -1;
            }
            spiIoctl(idx, SPI_IOC_SET_DUAL_QUAD_DIR, SPI_DUAL_QUAD_INPUT, 0);
        }
    }
    else
    {
        spiIoctl(idx, SPI_IOC_SET_DUAL_QUAD_MODE, SPI_DISABLE_DUAL_QUAD, 0);
        return 1;
    }
    return qspi_lines;
}

static rt_ssize_t nu_qspi_bus_xfer(struct rt_spi_device *device, struct rt_spi_message *message)
{
    struct nu_qspi *spi_bus;
    struct rt_qspi_configuration *qspi_configuration;
    struct rt_qspi_device *qspi_device;
    struct rt_qspi_message *qspi_message;
    int last_lines = 1;
    rt_uint8_t bytes_per_word;
    uint32_t idx;
    rt_ssize_t u32len = 0;
    rt_bool_t is_qspi_dev = RT_FALSE;

    RT_ASSERT(device != RT_NULL);
    RT_ASSERT(message != RT_NULL);

    spi_bus = (struct nu_qspi *)device->bus;
    idx = spi_bus->idx;
    qspi_configuration = &spi_bus->configuration;
    qspi_device = (struct rt_qspi_device *)device;
    is_qspi_dev = (qspi_device->config.qspi_dl_width == 1 ||
                   qspi_device->config.qspi_dl_width == 2 ||
                   qspi_device->config.qspi_dl_width == 4)
                      ? RT_TRUE
                      : RT_FALSE;

    bytes_per_word = qspi_configuration->parent.data_width / 8;
    if (bytes_per_word == 0)
    {
        LOG_E("QSPI bus is not configured (data_width=0).");
        return -RT_EINVAL;
    }

    if (message->cs_take && !(qspi_configuration->parent.mode & RT_SPI_NO_CS))
    {
        /* /CS: active (CS0 only; use GPIO pin for CS1). */
        spiIoctl(idx, SPI_IOC_ENABLE_SS, SPI_SS_SS0, 0);
    }

    if (is_qspi_dev)
    {
        rt_bool_t bitlen_switched = RT_FALSE;

        qspi_message = (struct rt_qspi_message *)message;

        /* Command / Address / Alternate / Dummy stages are always 8-bit transfers. */
        if (bytes_per_word != 1 &&
            (qspi_message->instruction.qspi_lines != 0 ||
             qspi_message->address.size > 0 ||
             qspi_message->alternate_bytes.size > 0 ||
             qspi_message->dummy_cycles > 0))
        {
            spiIoctl(idx, SPI_IOC_SET_TX_BITLEN, 8, 0);
            bitlen_switched = RT_TRUE;
        }

        /* Command stage */
        if (qspi_message->instruction.qspi_lines != 0)
        {
            int lines = nu_qspi_mode_config(spi_bus, (rt_uint8_t *)&qspi_message->instruction.content,
                                            RT_NULL, qspi_message->instruction.qspi_lines);
            if (lines < 0)
            {
                u32len = -RT_EINVAL;
                goto exit_nu_qspi_xfer;
            }
            last_lines = lines;
            nu_qspi_transfer(spi_bus,
                             (rt_uint8_t *)&qspi_message->instruction.content,
                             RT_NULL,
                             1,
                             1);
        }

        /* Address stage */
        if (qspi_message->address.size > 0)
        {
            rt_uint32_t u32ReversedAddr = 0;
            rt_uint32_t u32AddrNumOfByte = qspi_message->address.size / 8;
            int lines;
            switch (u32AddrNumOfByte)
            {
            case 1:
                u32ReversedAddr = (qspi_message->address.content & 0xff);
                break;
            case 2:
                nu_set16_be((rt_uint8_t *)&u32ReversedAddr, qspi_message->address.content);
                break;
            case 3:
                nu_set24_be((rt_uint8_t *)&u32ReversedAddr, qspi_message->address.content);
                break;
            case 4:
                nu_set32_be((rt_uint8_t *)&u32ReversedAddr, qspi_message->address.content);
                break;
            default:
                u32len = -RT_EINVAL;
                goto exit_nu_qspi_xfer;
            }
            lines = nu_qspi_mode_config(spi_bus, (rt_uint8_t *)&u32ReversedAddr, RT_NULL,
                                        qspi_message->address.qspi_lines);
            if (lines < 0)
            {
                u32len = -RT_EINVAL;
                goto exit_nu_qspi_xfer;
            }
            last_lines = lines;
            nu_qspi_transfer(spi_bus,
                             (rt_uint8_t *)&u32ReversedAddr,
                             RT_NULL,
                             u32AddrNumOfByte,
                             1);
        }

        /* alternate_bytes stage (size is in bits: 8..32) */
        if ((qspi_message->alternate_bytes.size > 0) && (qspi_message->alternate_bytes.size <= 32))
        {
            rt_uint32_t u32AlternateByte = 0;
            rt_uint32_t u32NumOfByte = qspi_message->alternate_bytes.size / 8;
            int lines;
            switch (u32NumOfByte)
            {
            case 1:
                u32AlternateByte = (qspi_message->alternate_bytes.content & 0xff);
                break;
            case 2:
                nu_set16_be((rt_uint8_t *)&u32AlternateByte, qspi_message->alternate_bytes.content);
                break;
            case 3:
                nu_set24_be((rt_uint8_t *)&u32AlternateByte, qspi_message->alternate_bytes.content);
                break;
            case 4:
                nu_set32_be((rt_uint8_t *)&u32AlternateByte, qspi_message->alternate_bytes.content);
                break;
            default:
                u32len = -RT_EINVAL;
                goto exit_nu_qspi_xfer;
            }
            lines = nu_qspi_mode_config(spi_bus, (rt_uint8_t *)&u32AlternateByte, RT_NULL,
                                        qspi_message->alternate_bytes.qspi_lines);
            if (lines < 0)
            {
                u32len = -RT_EINVAL;
                goto exit_nu_qspi_xfer;
            }
            last_lines = lines;
            nu_qspi_transfer(spi_bus,
                             (rt_uint8_t *)&u32AlternateByte,
                             RT_NULL,
                             u32NumOfByte,
                             1);
        }

        /* Dummy_cycles stage */
        if (qspi_message->dummy_cycles > 0)
        {
            rt_uint32_t dummy_bytes;

            if (last_lines != 1 && last_lines != 2 && last_lines != 4)
            {
                last_lines = 1;
            }
            dummy_bytes = qspi_message->dummy_cycles / (8 / last_lines);
            if (dummy_bytes > 0)
            {
                spi_bus->dummy = 0x00;
                nu_qspi_mode_config(spi_bus, (rt_uint8_t *)&spi_bus->dummy, RT_NULL, last_lines);
                /* Pass RT_NULL as TX buffer so polling sends zeros without OOB read. */
                nu_qspi_transfer(spi_bus, RT_NULL, RT_NULL, (int)dummy_bytes, 1);
            }
        }

        if (bitlen_switched)
        {
            uint32_t u32BitLen = (qspi_configuration->parent.data_width == 32) ? 0U : (uint32_t)qspi_configuration->parent.data_width;
            spiIoctl(idx, SPI_IOC_SET_TX_BITLEN, u32BitLen, 0);
        }

        if (message->length > 0)
        {
            /* Data stage */
            if (nu_qspi_mode_config(spi_bus, (rt_uint8_t *)message->send_buf,
                                    (rt_uint8_t *)message->recv_buf, qspi_message->qspi_data_lines) < 0)
            {
                u32len = -RT_EINVAL;
                goto exit_nu_qspi_xfer;
            }
            nu_qspi_transfer(spi_bus,
                             (rt_uint8_t *)message->send_buf,
                             (rt_uint8_t *)message->recv_buf,
                             (int)message->length,
                             bytes_per_word);
            u32len = (rt_ssize_t)message->length;
        }
        else
        {
            u32len = 1;
        }
    }
    else
    {
        /* Standard 1-line SPI message */
        nu_qspi_mode_config(spi_bus, (rt_uint8_t *)message->send_buf, (rt_uint8_t *)message->recv_buf, 1);
        if (message->length > 0)
        {
            nu_qspi_transfer(spi_bus,
                             (rt_uint8_t *)message->send_buf,
                             (rt_uint8_t *)message->recv_buf,
                             (int)message->length,
                             bytes_per_word);
            u32len = (rt_ssize_t)message->length;
        }
    }

exit_nu_qspi_xfer:
    if (message->cs_release && !(qspi_configuration->parent.mode & RT_SPI_NO_CS))
    {
        /* /CS: deactivate */
        spiIoctl(idx, SPI_IOC_DISABLE_SS, SPI_SS_SS0, 0);
    }

    return u32len;
}

static int nu_qspi_register_bus(struct nu_qspi *spi_bus, const char *name)
{
    return rt_qspi_bus_register(&spi_bus->dev, name, &nu_qspi_poll_ops);
}

/**
 * Hardware SPI Initial
 */
static int rt_hw_qspi_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    for (i = (QSPI_START + 1); i < QSPI_CNT; i++)
    {
        nu_sys_ipclk_enable(nu_qspi_arr[i].clkidx);

        nu_sys_ip_reset(nu_qspi_arr[i].rstidx);

        if (spiOpen(nu_qspi_arr[i].idx) != 0)
        {
            LOG_E("Failed to open %s", nu_qspi_arr[i].name);
            return -RT_ERROR;
        }

        ret = nu_qspi_register_bus(&nu_qspi_arr[i], nu_qspi_arr[i].name);
        RT_ASSERT(ret == RT_EOK);
    }

    return (int)ret;
}

INIT_DEVICE_EXPORT(rt_hw_qspi_init);

rt_err_t nu_qspi_bus_attach_device(const char *bus_name, const char *device_name, rt_uint8_t data_line_width,
                                   void (*enter_qspi_mode)(struct rt_qspi_device *device),
                                   void (*exit_qspi_mode)(struct rt_qspi_device *device))
{
    struct rt_qspi_device *qspi_device = RT_NULL;
    rt_err_t result = RT_EOK;

    RT_ASSERT(bus_name != RT_NULL);
    RT_ASSERT(device_name != RT_NULL);
    RT_ASSERT(data_line_width == 1 || data_line_width == 2 || data_line_width == 4);

    qspi_device = (struct rt_qspi_device *)rt_calloc(1, sizeof(struct rt_qspi_device));
    if (qspi_device == RT_NULL)
    {
        LOG_E("no memory, qspi bus attach device failed!");
        result = -RT_ENOMEM;
        goto __exit;
    }

    qspi_device->enter_qspi_mode = enter_qspi_mode;
    qspi_device->exit_qspi_mode = exit_qspi_mode;
    qspi_device->config.qspi_dl_width = data_line_width;

    result = rt_spi_bus_attach_device(&qspi_device->parent, device_name, bus_name, RT_NULL);

__exit:
    if (result != RT_EOK)
    {
        if (qspi_device)
        {
            rt_free(qspi_device);
        }
    }

    return result;
}
