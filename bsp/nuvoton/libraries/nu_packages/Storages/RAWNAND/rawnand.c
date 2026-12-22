/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(NU_PKG_USING_RAWNAND) || defined(BSP_USING_FMINAND)

#include "rawnand.h"
#include <rthw.h>
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "nu.rawnand"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* Types / Structures --------------------------------------------------------*/
struct rawnand_size_entry
{
    rt_uint8_t dev_id;
    rt_uint32_t size_mb;
};

/* Static Variables ----------------------------------------------------------*/
static const struct rawnand_size_entry s_jedec_size_table[] =
{
    { 0xA1U, 128U  }, { 0xF1U, 128U  }, { 0xB1U, 128U  }, { 0xC1U, 128U  }, { 0xD1U, 128U  },
    { 0xAAU, 256U  }, { 0xDAU, 256U  }, { 0xBAU, 256U  }, { 0xCAU, 256U  },
    { 0xACU, 512U  }, { 0xDCU, 512U  }, { 0xBCU, 512U  }, { 0xCCU, 512U  },
    { 0xA3U, 1024U }, { 0xD3U, 1024U }, { 0xB3U, 1024U }, { 0xC3U, 1024U },
    { 0xA5U, 2048U }, { 0xD5U, 2048U }, { 0xB5U, 2048U }, { 0xC5U, 2048U }
};

/* Functions Implementation --------------------------------------------------*/
static rt_uint16_t rawnand_get_le16(const rt_uint8_t *p)
{
    return (rt_uint16_t)((rt_uint16_t)p[0] | ((rt_uint16_t)p[1] << 8));
}

static rt_uint32_t rawnand_get_le32(const rt_uint8_t *p)
{
    return (rt_uint32_t)p[0] |
           ((rt_uint32_t)p[1] << 8) |
           ((rt_uint32_t)p[2] << 16) |
           ((rt_uint32_t)p[3] << 24);
}

static rt_uint8_t rawnand_read_status(nu_rawnand_bus_t bus)
{
    rt_uint8_t status = 0U;

    bus->ops->send_cmd(bus, RAWNAND_CMD_STATUS);
    bus->ops->read_buf_pio(bus, &status, 1U);
    return status;
}

static rt_err_t rawnand_try_parse_onfi(nu_rawnand_bus_t bus)
{
    rt_uint8_t sig[4];
    rt_uint8_t param[RAWNAND_ONFI_PARAM_LEN];
    nu_rawnand_chip_t chip = &bus->chip;
    rt_uint32_t lun_blocks;
    rt_uint32_t lun_cnt;
    rt_err_t err;

    bus->ops->select_cs(bus, 0);
    bus->ops->send_cmd(bus, RAWNAND_CMD_READID);
    bus->ops->send_addr(bus, 0x20, -1, RT_FALSE);
    bus->ops->read_buf_pio(bus, sig, sizeof(sig));

    if ((sig[0] != 'O') || (sig[1] != 'N') || (sig[2] != 'F') || (sig[3] != 'I'))
    {
        return -RT_ENOSYS;
    }

    bus->ops->send_cmd(bus, RAWNAND_CMD_PARAM);
    bus->ops->send_addr(bus, 0x00, -1, RT_FALSE);
    rt_hw_us_delay(10);
    err = bus->ops->wait_ready(bus);
    if (err != RT_EOK)
    {
        return err;
    }

    bus->ops->read_buf_pio(bus, param, sizeof(param));
    if ((param[0] != 'O') || (param[1] != 'N') || (param[2] != 'F') || (param[3] != 'I'))
    {
        return -RT_ERROR;
    }

    chip->page_size       = rawnand_get_le32(&param[80]);
    chip->oob_size        = rawnand_get_le16(&param[84]);
    chip->pages_per_block = rawnand_get_le32(&param[92]);
    lun_blocks            = rawnand_get_le32(&param[96]);
    lun_cnt               = (param[100] > 0U) ? param[100] : 1U;
    chip->total_blocks    = lun_blocks * lun_cnt;
    chip->total_size      = (rt_uint64_t)chip->total_blocks *
                            (rt_uint64_t)chip->pages_per_block *
                            (rt_uint64_t)chip->page_size;

    return RT_EOK;
}

static rt_err_t rawnand_parse_jedec_ext_id(nu_rawnand_chip_t chip)
{
    rt_size_t i;
    rt_uint32_t size_mb = 0U;
    rt_uint32_t block_size;
    rt_uint8_t ext = chip->id[3];

    for (i = 0U; i < sizeof(s_jedec_size_table) / sizeof(s_jedec_size_table[0]); i++)
    {
        if (s_jedec_size_table[i].dev_id == chip->id[1])
        {
            size_mb = s_jedec_size_table[i].size_mb;
            break;
        }
    }

    if (size_mb == 0U)
    {
        return -RT_ENOSYS;
    }

    chip->page_size       = 1024U << (ext & 0x03U);
    chip->oob_size        = (8U << ((ext >> 2) & 0x01U)) * (chip->page_size >> 9);
    block_size            = (64U * 1024U) << ((ext >> 4) & 0x03U);
    chip->pages_per_block = block_size / chip->page_size;
    chip->total_size      = (rt_uint64_t)size_mb << 20;
    chip->total_blocks    = (rt_uint32_t)(chip->total_size / block_size);

    return RT_EOK;
}

rt_bool_t nu_rawnand_is_buf_all_ff(const rt_uint8_t *buf, rt_uint32_t len)
{
    rt_uint32_t i;

    for (i = 0U; i < len; i++)
    {
        if (buf[i] != 0xFFU)
        {
            return RT_FALSE;
        }
    }

    return RT_TRUE;
}

rt_err_t nu_rawnand_chip_reset(nu_rawnand_bus_t bus)
{
    if ((bus == RT_NULL) || (bus->ops == RT_NULL))
    {
        return -RT_EINVAL;
    }

    bus->ops->select_cs(bus, 0);
    bus->ops->send_cmd(bus, RAWNAND_CMD_RESET);
    rt_hw_us_delay(5);
    return bus->ops->wait_ready(bus);
}

rt_err_t nu_rawnand_chip_read_id(nu_rawnand_bus_t bus, rt_uint8_t *id_buf, rt_uint32_t len)
{
    if ((bus == RT_NULL) || (bus->ops == RT_NULL) || (id_buf == RT_NULL) || (len == 0U))
    {
        return -RT_EINVAL;
    }

    bus->ops->select_cs(bus, 0);
    bus->ops->send_cmd(bus, RAWNAND_CMD_READID);
    bus->ops->send_addr(bus, 0x00, -1, RT_FALSE);
    bus->ops->read_buf_pio(bus, id_buf, len);

    if (((id_buf[0] == 0x00U) || (id_buf[0] == 0xFFU)) &&
        ((len < 2U) || (id_buf[1] == 0x00U) || (id_buf[1] == 0xFFU)))
    {
        return -RT_EIO;
    }

    return RT_EOK;
}

rt_err_t nu_rawnand_chip_detect(nu_rawnand_bus_t bus)
{
    rt_err_t err;

    if ((bus == RT_NULL) || (bus->ops == RT_NULL))
    {
        return -RT_EINVAL;
    }

    rt_memset(&bus->chip, 0, sizeof(bus->chip));

    err = nu_rawnand_chip_reset(bus);
    if (err != RT_EOK)
    {
        return err;
    }

    err = nu_rawnand_chip_read_id(bus, bus->chip.id, RAWNAND_ID_LEN);
    if (err != RT_EOK)
    {
        LOG_E("No Raw NAND flash detected.");
        return err;
    }

    err = rawnand_try_parse_onfi(bus);
    if (err != RT_EOK)
    {
        err = rawnand_parse_jedec_ext_id(&bus->chip);
    }
    if (err != RT_EOK)
    {
        LOG_E("Unsupported NAND ID: %02x %02x %02x %02x",
              bus->chip.id[0], bus->chip.id[1], bus->chip.id[2], bus->chip.id[3]);
        return err;
    }

    bus->chip.row_addr_3byte = (bus->chip.total_size > (128ULL << 20)) ? RT_TRUE : RT_FALSE;

    if (bus->ops->configure_bch != RT_NULL)
    {
        err = bus->ops->configure_bch(bus, &bus->chip);
    }

    return err;
}

rt_err_t nu_rawnand_read_oob_raw(nu_rawnand_bus_t bus,
                                 rt_uint32_t page,
                                 rt_uint8_t *oob_buf,
                                 rt_uint32_t len)
{
    rt_err_t err;

    if ((bus == RT_NULL) || (oob_buf == RT_NULL) || (len == 0U))
    {
        return -RT_EINVAL;
    }

    bus->ops->select_cs(bus, 0);
    bus->ops->send_cmd(bus, RAWNAND_CMD_READ0);
    bus->ops->send_addr(bus, (rt_int32_t)bus->chip.page_size,
                        (rt_int32_t)page,
                        bus->chip.row_addr_3byte);
    bus->ops->send_cmd(bus, RAWNAND_CMD_READSTART);

    err = bus->ops->wait_ready(bus);
    if (err != RT_EOK)
    {
        return err;
    }

    bus->ops->read_buf_pio(bus, oob_buf, len);
    return RT_EOK;
}

rt_err_t nu_rawnand_write_oob_raw(nu_rawnand_bus_t bus,
                                  rt_uint32_t page,
                                  const rt_uint8_t *oob_buf,
                                  rt_uint32_t len)
{
    rt_err_t err;
    rt_uint8_t status;

    if ((bus == RT_NULL) || (oob_buf == RT_NULL) || (len == 0U))
    {
        return -RT_EINVAL;
    }

    bus->ops->select_cs(bus, 0);
    bus->ops->send_cmd(bus, RAWNAND_CMD_SEQIN);
    bus->ops->send_addr(bus, (rt_int32_t)bus->chip.page_size,
                        (rt_int32_t)page,
                        bus->chip.row_addr_3byte);
    bus->ops->write_buf_pio(bus, oob_buf, len);
    bus->ops->send_cmd(bus, RAWNAND_CMD_PAGEPROG);

    err = bus->ops->wait_ready(bus);
    if (err != RT_EOK)
    {
        return err;
    }

    status = rawnand_read_status(bus);
    return ((status & RAWNAND_STATUS_FAIL) != 0U) ? -RT_EIO : RT_EOK;
}

rt_err_t nu_rawnand_chip_erase_block(nu_rawnand_bus_t bus, rt_uint32_t block)
{
    rt_uint32_t page;
    rt_uint8_t status;
    rt_err_t err;

    if ((bus == RT_NULL) || (block >= bus->chip.total_blocks))
    {
        return -RT_EINVAL;
    }

    page = block * bus->chip.pages_per_block;

    bus->ops->select_cs(bus, 0);
    bus->ops->send_cmd(bus, RAWNAND_CMD_ERASE1);
    bus->ops->send_addr(bus, -1, (rt_int32_t)page, bus->chip.row_addr_3byte);
    bus->ops->send_cmd(bus, RAWNAND_CMD_ERASE2);

    err = bus->ops->wait_ready(bus);
    if (err != RT_EOK)
    {
        return err;
    }

    status = rawnand_read_status(bus);
    if (((status & RAWNAND_STATUS_FAIL) != 0U) || ((status & RAWNAND_STATUS_WP) == 0U))
    {
        return -RT_EIO;
    }

    return RT_EOK;
}

rt_bool_t nu_rawnand_chip_check_bad(nu_rawnand_bus_t bus, rt_uint32_t block)
{
    rt_uint32_t base_page;
    rt_uint32_t idx;
    rt_uint8_t marker = 0U;

    if ((bus == RT_NULL) || (block >= bus->chip.total_blocks))
    {
        return RT_TRUE;
    }

    base_page = block * bus->chip.pages_per_block;

    /* Check factory bad-block marker at OOB byte 0 of page 0 and page 1 */
    for (idx = 0U; idx < 2U; idx++)
    {
        if (nu_rawnand_read_oob_raw(bus, base_page + idx, &marker, 1U) != RT_EOK)
        {
            return RT_TRUE;
        }
        if (marker != 0xFFU)
        {
            return RT_TRUE;
        }
    }

    return RT_FALSE;
}

rt_err_t nu_rawnand_chip_mark_bad(nu_rawnand_bus_t bus, rt_uint32_t block)
{
    rt_uint8_t marker[2] = { 0x00U, 0x00U };
    rt_uint32_t page;

    if ((bus == RT_NULL) || (block >= bus->chip.total_blocks))
    {
        return -RT_EINVAL;
    }

    (void)nu_rawnand_chip_erase_block(bus, block);
    page = block * bus->chip.pages_per_block;
    return nu_rawnand_write_oob_raw(bus, page, marker, sizeof(marker));
}

rt_err_t nu_rawnand_chip_write_page_raw(nu_rawnand_bus_t bus,
                                        rt_uint32_t page,
                                        const rt_uint8_t *data,
                                        rt_uint32_t data_len)
{
    rt_err_t err;
    rt_uint8_t status;

    if ((bus == RT_NULL) || (data == RT_NULL) ||
        (data_len == 0U) || (data_len > bus->chip.page_size))
    {
        return -RT_EINVAL;
    }

    bus->ops->select_cs(bus, 0);
    bus->ops->send_cmd(bus, RAWNAND_CMD_SEQIN);
    bus->ops->send_addr(bus, 0, (rt_int32_t)page, bus->chip.row_addr_3byte);
    bus->ops->write_buf_pio(bus, data, data_len);
    bus->ops->send_cmd(bus, RAWNAND_CMD_PAGEPROG);

    err = bus->ops->wait_ready(bus);
    if (err != RT_EOK)
    {
        return err;
    }

    status = rawnand_read_status(bus);
    return ((status & RAWNAND_STATUS_FAIL) != 0U) ? -RT_EIO : RT_EOK;
}

#endif /* defined(NU_PKG_USING_RAWNAND) || defined(BSP_USING_FMINAND) */
