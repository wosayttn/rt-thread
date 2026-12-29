/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(NU_PKG_USING_SPINAND)

#include "spinand.h"
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "nu.spinand"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* Standard SPI-NAND command opcodes */
#define SPINAND_CMD_RESET         0xFFU
#define SPINAND_CMD_READ_ID       0x9FU
#define SPINAND_CMD_GET_FEATURE   0x0FU
#define SPINAND_CMD_SET_FEATURE   0x1FU
#define SPINAND_CMD_WRITE_ENABLE  0x06U
#define SPINAND_CMD_PAGE_READ     0x13U
#define SPINAND_CMD_READ_NORMAL   0x03U
#define SPINAND_CMD_QUAD_LOAD     0x32U
#define SPINAND_CMD_QUAD_RND_LOAD 0x34U
#define SPINAND_CMD_PROGRAM_EXEC  0x10U
#define SPINAND_CMD_BLOCK_ERASE   0xD8U
#define SPINAND_CMD_DIE_SELECT    0xC2U

/* Status register addresses */
#define SPINAND_REG_PROTECTION 0xA0U
#define SPINAND_REG_CONFIG     0xB0U
#define SPINAND_REG_STATUS     0xC0U

/* Status register bitmasks */
#define SPINAND_CFG_QE_EN    0x01U
#define SPINAND_CFG_BUF_EN   0x08U
#define SPINAND_CFG_ECC_EN   0x10U
#define SPINAND_CFG_OTP_EN   0x40U
#define SPINAND_SR_OIP       0x01U
#define SPINAND_SR_EFAIL     0x04U
#define SPINAND_SR_PFAIL     0x08U
#define SPINAND_SR_ECC_SHIFT 4U
#define SPINAND_SR_ECC_MASK  0x03U

/* ONFI Parameter Page constants (ONFI 1.0+) */
#define SPINAND_ONFI_PAGE_SIZE 256U
#define SPINAND_ONFI_COPIES    3U
#define SPINAND_ONFI_CRC_INIT  0x4F4EU
#define SPINAND_ONFI_CRC_POLY  0x8005U

#define SPINAND_BUSY_TIMEOUT_MS 3000U

/* 2-bit per block RAM bad-block marker cache states */
#define SPINAND_BBT_UNKNOWN 0x00U
#define SPINAND_BBT_GOOD    0x01U
#define SPINAND_BBT_BAD     0x02U
#define SPINAND_BBT_MASK    0x03U

/* Static Variables ----------------------------------------------------------*/
static const struct nu_spinand_info s_spinand_flash_list[] = {
    /* Winbond W25N01GV: 128 MB, 2048+64, 64 ppb, 1024 blocks, 16 B ECC-protected UD1 */
    {
        .jedec_id = 0xEFAA21U,
        .page_size = 2048U,
        .oob_size = 64U,
        .quad_read_cmd = 0x6BU,
        .dummy_bytes = 1U,
        .blocks_per_die = 1024U,
        .pages_per_block = 64U,
        .die_count = 1U,
        .description = "Winbond W25N01GV 128MB (2048+64@64@1024)",
        .data_layout = { 0x04U, 0x04U, 0x14U, 0x04U, 0x24U, 0x04U, 0x34U, 0x04U, 0xFFU, 0x00U },
    },
    /* Winbond W25M02GV (MCP dual-die): 256 MB, 2048+64, 64 ppb, 2x1024 blocks */
    {
        .jedec_id = 0xEFAB21U,
        .page_size = 2048U,
        .oob_size = 64U,
        .quad_read_cmd = 0x6BU,
        .dummy_bytes = 1U,
        .blocks_per_die = 1024U,
        .pages_per_block = 64U,
        .die_count = 2U,
        .description = "Winbond W25M02GV 256MB MCP (2048+64@64@2x1024)",
        .data_layout = { 0x04U, 0x04U, 0x14U, 0x04U, 0x24U, 0x04U, 0x34U, 0x04U, 0xFFU, 0x00U },
    },
    /* Winbond W25N02KV: 256 MB, 2048+64, 64 ppb, 2048 blocks, 16 B ECC-protected UD1 */
    {
        .jedec_id = 0xEFAA22U,
        .page_size = 2048U,
        .oob_size = 64U,
        .quad_read_cmd = 0x6BU,
        .dummy_bytes = 1U,
        .blocks_per_die = 2048U,
        .pages_per_block = 64U,
        .die_count = 1U,
        .description = "Winbond W25N02KV 256MB (2048+64@64@2048)",
        .data_layout = { 0x04U, 0x04U, 0x14U, 0x04U, 0x24U, 0x04U, 0x34U, 0x04U, 0xFFU, 0x00U },
    },
    /* Winbond W25N02JW / 0xEFBF22: 256 MB, 2048+64, 64 ppb, 2048 blocks, 16 B ECC-protected UD1 */
    {
        .jedec_id = 0xEFBF22U,
        .page_size = 2048U,
        .oob_size = 64U,
        .quad_read_cmd = 0x6BU,
        .dummy_bytes = 1U,
        .blocks_per_die = 2048U,
        .pages_per_block = 64U,
        .die_count = 1U,
        .description = "Winbond 256MB (2048+64@64@2048)",
        .data_layout = { 0x08U, 0x04U, 0x18U, 0x04U, 0x28U, 0x04U, 0x38U, 0x04U, 0xFFU, 0x00U },
    },
    /* Winbond W25N04KV / 0xEFBA23: 512 MB, 2048+64 spare usable, 64 ppb, 4096 blocks, 48 B ECC-protected UD1 */
    {
        .jedec_id = 0xEFBA23U,
        .page_size = 2048U,
        .oob_size = 64U,
        .quad_read_cmd = 0x6BU,
        .dummy_bytes = 1U,
        .blocks_per_die = 4096U,
        .pages_per_block = 64U,
        .die_count = 1U,
        .description = "Winbond 512MB (2048+128@64@4096)",
        .data_layout = { 0x04U, 0x0CU, 0x14U, 0x0CU, 0x24U, 0x0CU, 0x34U, 0x0CU, 0xFFU, 0x00U },
    },
};

#define SPINAND_LIST_ELEMENT_NUM (sizeof(s_spinand_flash_list) / sizeof(s_spinand_flash_list[0]))

/* Static Function Prototypes ------------------------------------------------*/
static const struct nu_spinand_ops s_spinand_ops_wb;

/* Functions Implementation --------------------------------------------------*/
rt_uint16_t nu_spinand_oob_free_size(const struct nu_spinand_info *info)
{
    rt_uint32_t idx;
    rt_uint16_t total = 0U;

    if (info == RT_NULL)
    {
        return 0U;
    }

    for (idx = 0U; (idx + 1U) < SPINAND_SPARE_LAYOUT_SIZE; idx += 2U)
    {
        rt_uint8_t offs = info->data_layout[idx];
        rt_uint8_t len = info->data_layout[idx + 1U];

        if ((offs == 0xFFU) || (len == 0U))
        {
            break;
        }
        if (((rt_uint32_t)offs + (rt_uint32_t)len) <= info->oob_size)
        {
            total = (rt_uint16_t)(total + len);
        }
    }

    return total;
}

void nu_spinand_oob_pack(const struct nu_spinand_info *info,
                         rt_uint8_t *raw_oob,
                         const rt_uint8_t *user_oob,
                         rt_uint32_t user_len)
{
    rt_uint32_t idx;
    rt_uint32_t copied = 0U;

    if ((info == RT_NULL) || (raw_oob == RT_NULL))
    {
        return;
    }

    /* Pre-fill with 0xFF so BBM (bytes 0..1) and HW-ECC slots are never disturbed */
    rt_memset(raw_oob, 0xFF, info->oob_size);

    if ((user_oob == RT_NULL) || (user_len == 0U))
    {
        return;
    }

    for (idx = 0U; ((idx + 1U) < SPINAND_SPARE_LAYOUT_SIZE) && (copied < user_len); idx += 2U)
    {
        rt_uint8_t offs = info->data_layout[idx];
        rt_uint8_t len = info->data_layout[idx + 1U];
        rt_uint32_t chunk;

        if ((offs == 0xFFU) || (len == 0U))
        {
            break;
        }
        if (((rt_uint32_t)offs + (rt_uint32_t)len) > info->oob_size)
        {
            break;
        }

        chunk = user_len - copied;
        if (chunk > len)
        {
            chunk = len;
        }

        rt_memcpy(&raw_oob[offs], &user_oob[copied], chunk);
        copied += chunk;
    }
}

void nu_spinand_oob_unpack(const struct nu_spinand_info *info,
                           const rt_uint8_t *raw_oob,
                           rt_uint8_t *user_oob,
                           rt_uint32_t user_len)
{
    rt_uint32_t idx;
    rt_uint32_t copied = 0U;

    if ((info == RT_NULL) || (raw_oob == RT_NULL) || (user_oob == RT_NULL) || (user_len == 0U))
    {
        return;
    }

    rt_memset(user_oob, 0xFF, user_len);

    for (idx = 0U; ((idx + 1U) < SPINAND_SPARE_LAYOUT_SIZE) && (copied < user_len); idx += 2U)
    {
        rt_uint8_t offs = info->data_layout[idx];
        rt_uint8_t len = info->data_layout[idx + 1U];
        rt_uint32_t chunk;

        if ((offs == 0xFFU) || (len == 0U))
        {
            break;
        }
        if (((rt_uint32_t)offs + (rt_uint32_t)len) > info->oob_size)
        {
            break;
        }

        chunk = user_len - copied;
        if (chunk > len)
        {
            chunk = len;
        }

        rt_memcpy(&user_oob[copied], &raw_oob[offs], chunk);
        copied += chunk;
    }
}

static rt_err_t spinand_get_feature(struct rt_qspi_device *qspi, rt_uint8_t reg_addr, rt_uint8_t *val)
{
    rt_uint8_t cmd[2] = { SPINAND_CMD_GET_FEATURE, reg_addr };

    if ((qspi == RT_NULL) || (val == RT_NULL))
    {
        return -RT_EINVAL;
    }

    return nu_qspi_send_then_recv(qspi, cmd, sizeof(cmd), val, 1U);
}

static rt_err_t spinand_wait_ready(struct rt_qspi_device *qspi, rt_uint8_t *out_sr)
{
    rt_tick_t start = rt_tick_get();
    rt_tick_t timeout = rt_tick_from_millisecond(SPINAND_BUSY_TIMEOUT_MS);
    rt_uint32_t fast_polls = 16U;
    rt_uint8_t sr = 0xFFU;
    rt_err_t ret;

    do
    {
        ret = spinand_get_feature(qspi, SPINAND_REG_STATUS, &sr);
        if (ret != RT_EOK)
        {
            return -RT_EIO;
        }

        if ((sr & SPINAND_SR_OIP) == 0U)
        {
            if (out_sr != RT_NULL)
            {
                *out_sr = sr;
            }
            return RT_EOK;
        }

        if (fast_polls > 0U)
        {
            fast_polls--;
        }
        else if (rt_thread_self() != RT_NULL)
        {
            rt_thread_yield();
        }
    } while ((rt_tick_get() - start) < timeout);

    LOG_E("SPI-NAND wait ready timeout (SR=0x%02X).", sr);
    return -RT_ETIMEOUT;
}

static rt_err_t spinand_set_feature(struct rt_qspi_device *qspi, rt_uint8_t reg_addr, rt_uint8_t val)
{
    rt_uint8_t cmd[3] = { SPINAND_CMD_SET_FEATURE, reg_addr, val };
    rt_err_t ret;

    if (qspi == RT_NULL)
    {
        return -RT_EINVAL;
    }

    ret = nu_qspi_send(qspi, cmd, sizeof(cmd));
    if (ret != RT_EOK)
    {
        return ret;
    }

    return spinand_wait_ready(qspi, RT_NULL);
}

static rt_err_t spinand_write_enable(struct rt_qspi_device *qspi)
{
    rt_uint8_t cmd = SPINAND_CMD_WRITE_ENABLE;

    return nu_qspi_send(qspi, &cmd, 1U);
}

static rt_err_t spinand_wb_die_select(nu_spinand_bus_t bus, rt_uint8_t die_id)
{
    rt_uint8_t cmd[2] = { SPINAND_CMD_DIE_SELECT, die_id };
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL))
    {
        return -RT_EINVAL;
    }

    if (bus->info.die_count <= 1U)
    {
        return RT_EOK;
    }

    if (bus->active_die == die_id)
    {
        return RT_EOK;
    }

    ret = nu_qspi_send(bus->qspi_device, cmd, sizeof(cmd));
    if (ret == RT_EOK)
    {
        bus->active_die = die_id;
    }

    return ret;
}

static rt_err_t spinand_select_die_for_page(nu_spinand_bus_t bus, rt_uint32_t page, rt_uint32_t *die_page)
{
    rt_uint32_t pages_per_die;
    rt_uint8_t target_die;

    if ((bus == RT_NULL) || (die_page == RT_NULL))
    {
        return -RT_EINVAL;
    }

    if (bus->info.die_count <= 1U)
    {
        if (page >= (bus->total_blocks * bus->info.pages_per_block))
        {
            return -RT_EINVAL;
        }
        *die_page = page;
        return RT_EOK;
    }

    pages_per_die = bus->info.blocks_per_die * bus->info.pages_per_block;
    target_die = (rt_uint8_t)(page / pages_per_die);
    if (target_die >= bus->info.die_count)
    {
        return -RT_EINVAL;
    }

    *die_page = page % pages_per_die;
    return bus->ops->die_select(bus, target_die);
}

static rt_err_t spinand_wb_program_dataload(nu_spinand_bus_t bus,
                                            rt_uint16_t col_addr,
                                            const rt_uint8_t *data_buf,
                                            rt_uint32_t data_len,
                                            const rt_uint8_t *spare_buf,
                                            rt_uint32_t spare_len)
{
    struct rt_qspi_message msgs[2];
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL))
    {
        return -RT_EINVAL;
    }

    if (!(((data_buf != RT_NULL) && (data_len > 0U)) || ((spare_buf != RT_NULL) && (spare_len > 0U))))
    {
        return -RT_EINVAL;
    }

    ret = spinand_write_enable(bus->qspi_device);
    if (ret != RT_EOK)
    {
        return ret;
    }

    rt_memset(msgs, 0, sizeof(msgs));

    msgs[0].instruction.content = SPINAND_CMD_QUAD_LOAD;
    msgs[0].instruction.qspi_lines = 1;
    msgs[0].address.content = col_addr;
    msgs[0].address.size = 16;
    msgs[0].address.qspi_lines = 1;
    msgs[0].qspi_data_lines = 4;
    msgs[0].parent.cs_take = 1;

    if ((data_buf != RT_NULL) && (data_len > 0U))
    {
        msgs[0].parent.send_buf = data_buf;
        msgs[0].parent.length = data_len;

        if ((spare_buf != RT_NULL) && (spare_len > 0U))
        {
            msgs[0].parent.cs_release = 0;
            msgs[0].parent.next = &msgs[1].parent;

            msgs[1].qspi_data_lines = 4;
            msgs[1].parent.cs_take = 0;
            msgs[1].parent.cs_release = 1;
            msgs[1].parent.send_buf = spare_buf;
            msgs[1].parent.length = spare_len;
        }
        else
        {
            msgs[0].parent.cs_release = 1;
            msgs[0].parent.next = RT_NULL;
        }
    }
    else if ((spare_buf != RT_NULL) && (spare_len > 0U))
    {
        msgs[0].parent.send_buf = spare_buf;
        msgs[0].parent.length = spare_len;
        msgs[0].parent.cs_release = 1;
        msgs[0].parent.next = RT_NULL;
    }
    else
    {
        return -RT_EINVAL;
    }

    return nu_qspi_transfer_message(bus->qspi_device, &msgs[0]);
}

static rt_err_t spinand_wb_program_random_dataload(nu_spinand_bus_t bus,
                                                   rt_uint16_t col_addr,
                                                   const rt_uint8_t *buf,
                                                   rt_uint32_t len)
{
    struct rt_qspi_message msg;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL) || (buf == RT_NULL) || (len == 0U))
    {
        return -RT_EINVAL;
    }

    rt_memset(&msg, 0, sizeof(msg));

    msg.instruction.content = SPINAND_CMD_QUAD_RND_LOAD;
    msg.instruction.qspi_lines = 1;
    msg.address.content = col_addr;
    msg.address.size = 16;
    msg.address.qspi_lines = 1;
    msg.qspi_data_lines = 4;
    msg.parent.cs_take = 1;
    msg.parent.cs_release = 1;
    msg.parent.send_buf = buf;
    msg.parent.length = len;
    msg.parent.next = RT_NULL;

    return nu_qspi_transfer_message(bus->qspi_device, &msg);
}

static rt_err_t spinand_wb_program_execute(nu_spinand_bus_t bus, rt_uint32_t page_addr)
{
    rt_uint8_t cmd[4];
    rt_uint8_t sr = 0U;
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL))
    {
        return -RT_EINVAL;
    }

    cmd[0] = SPINAND_CMD_PROGRAM_EXEC;
    cmd[1] = (rt_uint8_t)((page_addr >> 16) & 0xFFU);
    cmd[2] = (rt_uint8_t)((page_addr >> 8) & 0xFFU);
    cmd[3] = (rt_uint8_t)(page_addr & 0xFFU);

    ret = nu_qspi_send(bus->qspi_device, cmd, sizeof(cmd));
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = spinand_wait_ready(bus->qspi_device, &sr);
    if (ret != RT_EOK)
    {
        return -RT_MTD_EIO;
    }

    if ((sr & SPINAND_SR_PFAIL) != 0U)
    {
        LOG_E("SPI-NAND program fail at page %u (SR=0x%02X).", page_addr, sr);
        return -RT_MTD_EIO;
    }

    return RT_EOK;
}

static rt_err_t spinand_wb_read_dataload(nu_spinand_bus_t bus, rt_uint32_t page_addr)
{
    rt_uint8_t cmd[4];
    rt_uint8_t sr = 0U;
    rt_uint8_t ecc_status;
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL))
    {
        return -RT_EINVAL;
    }

    cmd[0] = SPINAND_CMD_PAGE_READ;
    cmd[1] = (rt_uint8_t)((page_addr >> 16) & 0xFFU);
    cmd[2] = (rt_uint8_t)((page_addr >> 8) & 0xFFU);
    cmd[3] = (rt_uint8_t)(page_addr & 0xFFU);

    ret = nu_qspi_send(bus->qspi_device, cmd, sizeof(cmd));
    if (ret != RT_EOK)
    {
        return -RT_MTD_EIO;
    }

    ret = spinand_wait_ready(bus->qspi_device, &sr);
    if (ret != RT_EOK)
    {
        return -RT_MTD_EIO;
    }

    ecc_status = (rt_uint8_t)((sr >> SPINAND_SR_ECC_SHIFT) & SPINAND_SR_ECC_MASK);
    if (ecc_status == 0x00U)
    {
        return RT_EOK;
    }
    if (ecc_status == 0x01U)
    {
        return -RT_MTD_EECC_CORRECT;
    }

    LOG_E("SPI-NAND uncorrectable ECC error at page %u (ECC=0x%x).", page_addr, ecc_status);
    return -RT_MTD_EECC;
}

static rt_err_t spinand_wb_read_quadoutput(nu_spinand_bus_t bus,
                                           rt_uint16_t col_addr,
                                           rt_uint8_t *buf,
                                           rt_uint32_t len)
{
    struct rt_qspi_message msg;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL) || (buf == RT_NULL) || (len == 0U))
    {
        return -RT_EINVAL;
    }

    rt_memset(&msg, 0, sizeof(msg));

    msg.instruction.content = bus->info.quad_read_cmd;
    msg.instruction.qspi_lines = 1;
    msg.address.content = col_addr;
    msg.address.size = 16;
    msg.address.qspi_lines = 1;
    msg.dummy_cycles = (rt_uint32_t)bus->info.dummy_bytes * 8U;
    msg.qspi_data_lines = 4;
    msg.parent.cs_take = 1;
    msg.parent.cs_release = 1;
    msg.parent.recv_buf = buf;
    msg.parent.length = len;
    msg.parent.next = RT_NULL;

    return nu_qspi_transfer_message(bus->qspi_device, &msg);
}

static rt_err_t spinand_wb_read_normal(nu_spinand_bus_t bus,
                                       rt_uint16_t col_addr,
                                       rt_uint8_t *buf,
                                       rt_uint32_t len)
{
    rt_uint8_t cmd[4];

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL) || (buf == RT_NULL) || (len == 0U))
    {
        return -RT_EINVAL;
    }

    cmd[0] = SPINAND_CMD_READ_NORMAL;
    cmd[1] = (rt_uint8_t)((col_addr >> 8) & 0xFFU);
    cmd[2] = (rt_uint8_t)(col_addr & 0xFFU);
    cmd[3] = 0x00U; /* 8 dummy clock cycles */

    return nu_qspi_send_then_recv(bus->qspi_device, cmd, sizeof(cmd), buf, len);
}

static rt_err_t spinand_wb_block_erase(nu_spinand_bus_t bus, rt_uint32_t page_addr)
{
    rt_uint8_t cmd[4];
    rt_uint8_t sr = 0U;
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL))
    {
        return -RT_EINVAL;
    }

    ret = spinand_write_enable(bus->qspi_device);
    if (ret != RT_EOK)
    {
        return ret;
    }

    cmd[0] = SPINAND_CMD_BLOCK_ERASE;
    cmd[1] = (rt_uint8_t)((page_addr >> 16) & 0xFFU);
    cmd[2] = (rt_uint8_t)((page_addr >> 8) & 0xFFU);
    cmd[3] = (rt_uint8_t)(page_addr & 0xFFU);

    ret = nu_qspi_send(bus->qspi_device, cmd, sizeof(cmd));
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = spinand_wait_ready(bus->qspi_device, &sr);
    if (ret != RT_EOK)
    {
        return -RT_MTD_EIO;
    }

    if ((sr & SPINAND_SR_EFAIL) != 0U)
    {
        LOG_E("SPI-NAND erase fail at page %u (SR=0x%02X).", page_addr, sr);
        return -RT_MTD_EIO;
    }

    return RT_EOK;
}

rt_err_t nu_spinand_jedecid_get(struct rt_qspi_device *qspi, rt_uint32_t *jedec_id)
{
    rt_uint8_t raw[4] = { 0 };
    rt_uint32_t id;
    rt_uint8_t cmd = SPINAND_CMD_READ_ID;

    if ((qspi == RT_NULL) || (jedec_id == RT_NULL))
    {
        return -RT_EINVAL;
    }

    if (nu_qspi_send_then_recv(qspi, &cmd, 1U, raw, sizeof(raw)) != RT_EOK)
    {
        return -RT_EIO;
    }

    /* Byte 0 is dummy; bytes 1..3 hold manufacturer + device ID */
    id = ((rt_uint32_t)raw[1] << 16) | ((rt_uint32_t)raw[2] << 8) | (rt_uint32_t)raw[3];
    if ((id == 0x000000U) || (id == 0xFFFFFFU))
    {
        return -RT_EIO;
    }

    *jedec_id = id;
    return RT_EOK;
}

static rt_uint16_t spinand_onfi_crc16(const rt_uint8_t *buf, rt_size_t len)
{
    rt_uint16_t crc = SPINAND_ONFI_CRC_INIT;
    rt_size_t i;

    for (i = 0U; i < len; i++)
    {
        rt_uint8_t bit;

        crc ^= (rt_uint16_t)((rt_uint16_t)buf[i] << 8);
        for (bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 0x8000U) != 0U)
            {
                crc = (rt_uint16_t)((crc << 1) ^ SPINAND_ONFI_CRC_POLY);
            }
            else
            {
                crc = (rt_uint16_t)(crc << 1);
            }
        }
    }

    return crc;
}

static rt_uint16_t spinand_le16(const rt_uint8_t *p)
{
    return (rt_uint16_t)(((rt_uint16_t)p[1] << 8) | (rt_uint16_t)p[0]);
}

static rt_uint32_t spinand_le32(const rt_uint8_t *p)
{
    return ((rt_uint32_t)p[3] << 24) |
           ((rt_uint32_t)p[2] << 16) |
           ((rt_uint32_t)p[1] << 8) |
           (rt_uint32_t)p[0];
}

static void spinand_copy_trimmed_ascii(char *dst, const rt_uint8_t *src, rt_size_t len)
{
    rt_size_t end = len;
    rt_size_t i;

    while ((end > 0U) && ((src[end - 1U] == ' ') || (src[end - 1U] == '\0') || (src[end - 1U] == 0xFFU)))
    {
        end--;
    }

    for (i = 0U; i < end; i++)
    {
        rt_uint8_t ch = src[i];
        dst[i] = ((ch >= 0x20U) && (ch <= 0x7EU)) ? (char)ch : ' ';
    }
    dst[end] = '\0';
}

static rt_err_t spinand_onfi_parse_page(const rt_uint8_t *raw,
                                        rt_uint8_t copy_idx,
                                        struct nu_spinand_onfi_params *params)
{
    rt_uint16_t expected_crc;
    rt_uint16_t calc_crc;
    rt_uint32_t page_size;
    rt_uint16_t oob_size;
    rt_uint32_t pages_per_block;
    rt_uint32_t blocks_per_lun;

    if ((raw[0] != 'O') || (raw[1] != 'N') || (raw[2] != 'F') || (raw[3] != 'I'))
    {
        return -RT_ERROR;
    }

    expected_crc = spinand_le16(&raw[254]);
    calc_crc = spinand_onfi_crc16(raw, 254U);
    if (calc_crc != expected_crc)
    {
        return -RT_ERROR;
    }

    page_size = spinand_le32(&raw[80]);
    oob_size = spinand_le16(&raw[84]);
    pages_per_block = spinand_le32(&raw[92]);
    blocks_per_lun = spinand_le32(&raw[96]);

    if ((page_size < 512U) || (page_size > 16384U) ||
        (oob_size < 16U) || (oob_size > SPINAND_MAX_OOB_SIZE) ||
        (pages_per_block == 0U) || (blocks_per_lun == 0U))
    {
        return -RT_EINVAL;
    }

    rt_memset(params, 0, sizeof(*params));
    params->revision = spinand_le16(&raw[4]);
    spinand_copy_trimmed_ascii(params->manufacturer, &raw[32], 12U);
    spinand_copy_trimmed_ascii(params->model, &raw[44], 20U);
    params->jedec_mfr_id = raw[64];
    params->page_size = page_size;
    params->oob_size = oob_size;
    params->pages_per_block = pages_per_block;
    params->blocks_per_lun = blocks_per_lun;
    params->lun_count = (raw[100] > 0U) ? raw[100] : 1U;
    params->bits_per_cell = raw[102];
    params->max_bad_blocks_per_lun = spinand_le16(&raw[103]);
    params->ecc_bits = raw[112];
    params->copy_index = copy_idx;
    params->crc = calc_crc;

    return RT_EOK;
}

rt_err_t nu_spinand_onfi_read(struct rt_qspi_device *qspi, struct nu_spinand_onfi_params *params)
{
    static const rt_uint32_t s_onfi_otp_pages[2] = { 0x01U, 0x04U };
    rt_uint8_t orig_cfg = 0U;
    rt_uint8_t otp_cfg;
    rt_uint8_t *raw;
    rt_uint32_t page_try;
    rt_err_t ret;

    if ((qspi == RT_NULL) || (params == RT_NULL))
    {
        return -RT_EINVAL;
    }

    raw = (rt_uint8_t *)rt_malloc_align(SPINAND_ONFI_PAGE_SIZE, RT_ALIGN_SIZE);
    if (raw == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    ret = spinand_get_feature(qspi, SPINAND_REG_CONFIG, &orig_cfg);
    if (ret != RT_EOK)
    {
        rt_free_align(raw);
        return ret;
    }

    /* Enter OTP area access mode with buffer read enabled */
    otp_cfg = (rt_uint8_t)(orig_cfg | SPINAND_CFG_OTP_EN | SPINAND_CFG_BUF_EN);
    ret = spinand_set_feature(qspi, SPINAND_REG_CONFIG, otp_cfg);
    if (ret != RT_EOK)
    {
        rt_free_align(raw);
        return ret;
    }

    ret = -RT_ENOSYS;
    for (page_try = 0U; page_try < (sizeof(s_onfi_otp_pages) / sizeof(s_onfi_otp_pages[0])); page_try++)
    {
        rt_uint32_t otp_page = s_onfi_otp_pages[page_try];
        rt_uint8_t read_page_cmd[4];
        rt_uint8_t copy_idx;

        read_page_cmd[0] = SPINAND_CMD_PAGE_READ;
        read_page_cmd[1] = (rt_uint8_t)((otp_page >> 16) & 0xFFU);
        read_page_cmd[2] = (rt_uint8_t)((otp_page >> 8) & 0xFFU);
        read_page_cmd[3] = (rt_uint8_t)(otp_page & 0xFFU);

        if (nu_qspi_send(qspi, read_page_cmd, sizeof(read_page_cmd)) != RT_EOK)
        {
            continue;
        }
        if (spinand_wait_ready(qspi, RT_NULL) != RT_EOK)
        {
            continue;
        }

        for (copy_idx = 0U; copy_idx < SPINAND_ONFI_COPIES; copy_idx++)
        {
            rt_uint16_t col_addr = (rt_uint16_t)((rt_uint32_t)copy_idx * SPINAND_ONFI_PAGE_SIZE);
            rt_uint8_t read_cmd[4];

            read_cmd[0] = SPINAND_CMD_READ_NORMAL;
            read_cmd[1] = (rt_uint8_t)((col_addr >> 8) & 0xFFU);
            read_cmd[2] = (rt_uint8_t)(col_addr & 0xFFU);
            read_cmd[3] = 0x00U; /* 8 dummy clock cycles */

            if (nu_qspi_send_then_recv(qspi, read_cmd, sizeof(read_cmd), raw, SPINAND_ONFI_PAGE_SIZE) != RT_EOK)
            {
                break;
            }

            if (spinand_onfi_parse_page(raw, copy_idx, params) == RT_EOK)
            {
                ret = RT_EOK;
                break;
            }
        }

        if (ret == RT_EOK)
        {
            break;
        }
    }

    /* Always restore original CONFIG register so chip exits OTP mode */
    if (spinand_set_feature(qspi, SPINAND_REG_CONFIG, orig_cfg) != RT_EOK)
    {
        LOG_W("Failed to restore SPI-NAND CONFIG register after ONFI probe.");
    }

    rt_free_align(raw);
    return ret;
}

rt_err_t nu_spinand_param_page_enter(struct rt_qspi_device *qspi, rt_uint8_t *orig_cfg)
{
    rt_uint8_t cfg = 0U;
    rt_uint8_t read_page_cmd[4] = { SPINAND_CMD_PAGE_READ, 0x00U, 0x00U, 0x01U };
    rt_err_t ret;

    if ((qspi == RT_NULL) || (orig_cfg == RT_NULL))
    {
        return -RT_EINVAL;
    }

    ret = spinand_get_feature(qspi, SPINAND_REG_CONFIG, &cfg);
    if (ret != RT_EOK)
    {
        return ret;
    }
    *orig_cfg = cfg;

    ret = spinand_set_feature(qspi, SPINAND_REG_CONFIG, (rt_uint8_t)(cfg | SPINAND_CFG_OTP_EN | SPINAND_CFG_BUF_EN));
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = nu_qspi_send(qspi, read_page_cmd, sizeof(read_page_cmd));
    if (ret != RT_EOK)
    {
        (void)spinand_set_feature(qspi, SPINAND_REG_CONFIG, cfg);
        return ret;
    }

    ret = spinand_wait_ready(qspi, RT_NULL);
    if (ret != RT_EOK)
    {
        (void)spinand_set_feature(qspi, SPINAND_REG_CONFIG, cfg);
        return ret;
    }

    return RT_EOK;
}

rt_err_t nu_spinand_param_page_exit(struct rt_qspi_device *qspi, rt_uint8_t orig_cfg)
{
    if (qspi == RT_NULL)
    {
        return -RT_EINVAL;
    }

    return spinand_set_feature(qspi, SPINAND_REG_CONFIG, orig_cfg);
}

static void spinand_fill_info_from_onfi(nu_spinand_bus_t bus,
                                        rt_uint32_t jedec_id,
                                        const struct nu_spinand_onfi_params *onfi)
{
    static const rt_uint8_t s_layout_oob64[SPINAND_SPARE_LAYOUT_SIZE] = {
        0x04U, 0x04U, 0x14U, 0x04U, 0x24U, 0x04U, 0x34U, 0x04U, 0xFFU, 0x00U
    };
    static const rt_uint8_t s_layout_oob128[SPINAND_SPARE_LAYOUT_SIZE] = {
        0x04U, 0x0CU, 0x14U, 0x0CU, 0x24U, 0x0CU, 0x34U, 0x0CU, 0xFFU, 0x00U
    };

    rt_memset(&bus->info, 0, sizeof(bus->info));
    bus->info.jedec_id = jedec_id;
    bus->info.page_size = (rt_uint16_t)onfi->page_size;
    bus->info.oob_size = onfi->oob_size;
    bus->info.quad_read_cmd = 0x6BU;
    bus->info.dummy_bytes = 1U;
    bus->info.blocks_per_die = onfi->blocks_per_lun;
    bus->info.pages_per_block = onfi->pages_per_block;
    bus->info.die_count = onfi->lun_count;

    if (onfi->oob_size >= 128U)
    {
        rt_memcpy(bus->info.data_layout, s_layout_oob128, sizeof(bus->info.data_layout));
    }
    else
    {
        rt_memcpy(bus->info.data_layout, s_layout_oob64, sizeof(bus->info.data_layout));
    }

    rt_snprintf(bus->onfi_desc, sizeof(bus->onfi_desc), "%s %s (ONFI)",
                (onfi->manufacturer[0] != '\0') ? onfi->manufacturer : "SPI-NAND",
                (onfi->model[0] != '\0') ? onfi->model : "Generic");
    bus->info.description = bus->onfi_desc;
}

static rt_err_t spinand_reset(struct rt_qspi_device *qspi)
{
    rt_uint8_t cmd = SPINAND_CMD_RESET;
    rt_err_t ret;

    ret = nu_qspi_send(qspi, &cmd, 1U);
    if (ret != RT_EOK)
    {
        return ret;
    }

    return spinand_wait_ready(qspi, RT_NULL);
}

static rt_err_t spinand_configure_die(struct rt_qspi_device *qspi, rt_uint32_t jedec_id)
{
    rt_uint8_t sr = 0U;
    rt_err_t ret;

    /* Unprotect all blocks (clear BP0..BP3, TB) */
    ret = spinand_get_feature(qspi, SPINAND_REG_PROTECTION, &sr);
    if (ret != RT_EOK)
    {
        return ret;
    }
    sr &= (rt_uint8_t)~0x7CU;
    ret = spinand_set_feature(qspi, SPINAND_REG_PROTECTION, sr);
    if (ret != RT_EOK)
    {
        return ret;
    }

    /* Enable on-die HWECC; enable BUF on Winbond or QE on other ONFI-compliant vendors */
    ret = spinand_get_feature(qspi, SPINAND_REG_CONFIG, &sr);
    if (ret != RT_EOK)
    {
        return ret;
    }
    sr |= SPINAND_CFG_ECC_EN;
    if ((jedec_id & 0xFF0000U) == 0xEF0000U)
    {
        sr |= SPINAND_CFG_BUF_EN;
    }
    else
    {
        sr |= SPINAND_CFG_QE_EN;
    }
    ret = spinand_set_feature(qspi, SPINAND_REG_CONFIG, sr);
    if (ret != RT_EOK)
    {
        return ret;
    }

    /* Verify ECC-E is active */
    ret = spinand_get_feature(qspi, SPINAND_REG_CONFIG, &sr);
    if ((ret != RT_EOK) || ((sr & SPINAND_CFG_ECC_EN) == 0U))
    {
        LOG_E("Failed to enable on-die HWECC (CFG=0x%02X).", sr);
        return -RT_EIO;
    }

    return RT_EOK;
}

/* RAM Bad Block Table Cache (2 bits per block) ------------------------------*/
static rt_uint8_t spinand_bbt_get(const struct nu_spinand_bus *bus, rt_uint32_t block)
{
    rt_uint32_t byte_idx;
    rt_uint32_t shift;

    if ((bus->bbt_cache == RT_NULL) || (block >= bus->total_blocks))
    {
        return SPINAND_BBT_UNKNOWN;
    }

    byte_idx = block >> 2;
    shift = (block & 0x03U) << 1;
    return (rt_uint8_t)((bus->bbt_cache[byte_idx] >> shift) & SPINAND_BBT_MASK);
}

static void spinand_bbt_set(nu_spinand_bus_t bus, rt_uint32_t block, rt_uint8_t state)
{
    rt_uint32_t byte_idx;
    rt_uint32_t shift;
    rt_uint8_t val;

    if ((bus->bbt_cache == RT_NULL) || (block >= bus->total_blocks))
    {
        return;
    }

    byte_idx = block >> 2;
    shift = (block & 0x03U) << 1;
    val = bus->bbt_cache[byte_idx] & (rt_uint8_t) ~(SPINAND_BBT_MASK << shift);
    bus->bbt_cache[byte_idx] = val | (rt_uint8_t)((state & SPINAND_BBT_MASK) << shift);
}

rt_err_t nu_spinand_bbt_init(nu_spinand_bus_t bus)
{
    rt_size_t cache_bytes;

    if ((bus == RT_NULL) || (bus->total_blocks == 0U))
    {
        return -RT_EINVAL;
    }

    if (bus->bbt_cache != RT_NULL)
    {
        rt_free(bus->bbt_cache);
        bus->bbt_cache = RT_NULL;
    }

    cache_bytes = (rt_size_t)((bus->total_blocks + 3U) >> 2);
    bus->bbt_cache = (rt_uint8_t *)rt_calloc(1U, cache_bytes);
    if (bus->bbt_cache == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    return RT_EOK;
}

void nu_spinand_bbt_deinit(nu_spinand_bus_t bus)
{
    if (bus == RT_NULL)
    {
        return;
    }

    if (bus->bbt_cache != RT_NULL)
    {
        rt_free(bus->bbt_cache);
        bus->bbt_cache = RT_NULL;
    }
    if (bus->oob_buf != RT_NULL)
    {
        rt_free_align(bus->oob_buf);
        bus->oob_buf = RT_NULL;
    }
    if (bus->move_buf != RT_NULL)
    {
        rt_free_align(bus->move_buf);
        bus->move_buf = RT_NULL;
    }
}

void nu_spinand_bbt_invalidate(nu_spinand_bus_t bus, rt_uint32_t block)
{
    if (bus == RT_NULL)
    {
        return;
    }

    spinand_bbt_set(bus, block, SPINAND_BBT_UNKNOWN);
}

rt_err_t nu_spinand_chip_init(nu_spinand_bus_t bus)
{
    rt_uint32_t idx;
    rt_uint32_t jedec_id = 0U;
    rt_uint8_t die;
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->qspi_device == RT_NULL))
    {
        return -RT_EINVAL;
    }

    ret = spinand_reset(bus->qspi_device);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = nu_spinand_jedecid_get(bus->qspi_device, &jedec_id);
    if (ret != RT_EOK)
    {
        LOG_E("No SPI-NAND flash detected.");
        return ret;
    }

    bus->ops = RT_NULL;
    bus->onfi_detected = RT_FALSE;
    for (idx = 0U; idx < SPINAND_LIST_ELEMENT_NUM; idx++)
    {
        if (jedec_id == s_spinand_flash_list[idx].jedec_id)
        {
            rt_memcpy(&bus->info, &s_spinand_flash_list[idx], sizeof(struct nu_spinand_info));
            if ((jedec_id & 0xFF0000U) == 0xEF0000U)
            {
                bus->ops = &s_spinand_ops_wb;
            }
            break;
        }
    }

    if (bus->ops == RT_NULL)
    {
        struct nu_spinand_onfi_params onfi;

        if (nu_spinand_onfi_read(bus->qspi_device, &onfi) == RT_EOK)
        {
            spinand_fill_info_from_onfi(bus, jedec_id, &onfi);
            bus->ops = &s_spinand_ops_wb;
            bus->onfi_detected = RT_TRUE;
            LOG_I("SPI-NAND [%06X] discovered via ONFI (copy %u, ECC=%u-bit): %u+%u@%u@%ux%u.",
                  jedec_id,
                  onfi.copy_index,
                  onfi.ecc_bits,
                  bus->info.page_size,
                  bus->info.oob_size,
                  bus->info.pages_per_block,
                  bus->info.blocks_per_die,
                  bus->info.die_count);
        }
        else
        {
            LOG_E("Unsupported SPI-NAND JEDEC ID: 0x%06X (no valid ONFI parameter page).", jedec_id);
            return -RT_ENOSYS;
        }
    }

    bus->active_die = SPINAND_DIE_ID0;
    bus->oob_free = nu_spinand_oob_free_size(&bus->info);
    bus->total_blocks = bus->info.blocks_per_die * ((bus->info.die_count > 0U) ? bus->info.die_count : 1U);

    for (die = 0U; die < ((bus->info.die_count > 0U) ? bus->info.die_count : 1U); die++)
    {
        if (bus->info.die_count > 1U)
        {
            ret = bus->ops->die_select(bus, die);
            if (ret != RT_EOK)
            {
                return ret;
            }
        }

        ret = spinand_configure_die(bus->qspi_device, jedec_id);
        if (ret != RT_EOK)
        {
            return ret;
        }
    }

    if (bus->info.die_count > 1U)
    {
        (void)bus->ops->die_select(bus, SPINAND_DIE_ID0);
    }

    if (bus->oob_buf == RT_NULL)
    {
        bus->oob_buf = (rt_uint8_t *)rt_malloc_align(SPINAND_MAX_OOB_SIZE, RT_ALIGN_SIZE);
        if (bus->oob_buf == RT_NULL)
        {
            return -RT_ENOMEM;
        }
    }

    LOG_I("SPI-NAND [%06X] %s, oob_free=%u B (HWECC+BUF enabled, unprotected).",
          jedec_id,
          bus->info.description,
          bus->oob_free);

    return RT_EOK;
}

static rt_uint32_t spinand_count_zero_bits(const rt_uint8_t *buf,
                                           rt_uint32_t len,
                                           rt_uint32_t limit)
{
    rt_uint32_t zeros = 0U;
    rt_uint32_t i;

    for (i = 0U; i < len; i++)
    {
        rt_uint8_t inv = (rt_uint8_t)~buf[i];
        while (inv != 0U)
        {
            inv &= (rt_uint8_t)(inv - 1U);
            zeros++;
            if (zeros > limit)
            {
                return zeros;
            }
        }
    }

    return zeros;
}

rt_err_t nu_spinand_chip_read_page(nu_spinand_bus_t bus,
                                   rt_uint32_t page,
                                   rt_uint8_t *data,
                                   rt_uint32_t data_len,
                                   rt_uint8_t *spare,
                                   rt_uint32_t spare_len)
{
    rt_uint32_t die_page = 0U;
    rt_err_t ecc_ret;
    rt_err_t io_ret;

    if ((bus == RT_NULL) || (bus->ops == RT_NULL))
    {
        return -RT_EINVAL;
    }
    if ((data != RT_NULL) && (data_len > bus->info.page_size))
    {
        return -RT_EINVAL;
    }

    io_ret = spinand_select_die_for_page(bus, page, &die_page);
    if (io_ret != RT_EOK)
    {
        return -RT_MTD_EIO;
    }

    ecc_ret = bus->ops->read_dataload(bus, die_page);
    if ((ecc_ret != RT_EOK) && (ecc_ret != -RT_MTD_EECC_CORRECT))
    {
        /*
         * Some ONFI SPI-NAND engines report -RT_MTD_EECC on a blank erased
         * page (or an erased page with <= 4 weak-1 bitflips).  Verify BBM
         * bytes 0..1 are 0xFF and total zero bits <= 4 before scrubbing.
         */
        if ((ecc_ret == -RT_MTD_EECC) && (data != RT_NULL) && (data_len > 0U) &&
            (bus->oob_buf != RT_NULL) && (bus->info.oob_size <= SPINAND_MAX_OOB_SIZE))
        {
            if ((bus->ops->read_quadoutput(bus, 0U, data, data_len) == RT_EOK) &&
                (bus->ops->read_quadoutput(bus, bus->info.page_size, bus->oob_buf, bus->info.oob_size) == RT_EOK) &&
                (bus->oob_buf[0] == 0xFFU) && (bus->oob_buf[1] == 0xFFU))
            {
                rt_uint32_t flips = spinand_count_zero_bits(data, data_len, 4U);
                if (flips <= 4U)
                {
                    flips += spinand_count_zero_bits(bus->oob_buf, bus->info.oob_size, 4U);
                    if (flips <= 4U)
                    {
                        rt_memset(data, 0xFF, data_len);
                        if ((spare != RT_NULL) && (spare_len > 0U))
                        {
                            rt_memset(spare, 0xFF, spare_len);
                        }
                        return RT_EOK;
                    }
                }
            }
        }
        return ecc_ret;
    }

    if ((data != RT_NULL) && (data_len > 0U))
    {
        io_ret = bus->ops->read_quadoutput(bus, 0U, data, data_len);
        if (io_ret != RT_EOK)
        {
            return -RT_MTD_EIO;
        }
    }

    if ((spare != RT_NULL) && (spare_len > 0U))
    {
        if ((bus->oob_buf == RT_NULL) || (bus->info.oob_size > SPINAND_MAX_OOB_SIZE))
        {
            return -RT_EINVAL;
        }

        io_ret = bus->ops->read_quadoutput(bus, bus->info.page_size, bus->oob_buf, bus->info.oob_size);
        if (io_ret != RT_EOK)
        {
            return -RT_MTD_EIO;
        }

        nu_spinand_oob_unpack(&bus->info, bus->oob_buf, spare, spare_len);
    }

    /* Preserve -RT_MTD_EECC_CORRECT so upper FS (e.g., YAFFS2) can scrub aging blocks */
    return ecc_ret;
}

rt_err_t nu_spinand_chip_write_page(nu_spinand_bus_t bus,
                                    rt_uint32_t page,
                                    const rt_uint8_t *data,
                                    rt_uint32_t data_len,
                                    const rt_uint8_t *spare,
                                    rt_uint32_t spare_len)
{
    rt_uint32_t die_page = 0U;
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->ops == RT_NULL) || (bus->oob_buf == RT_NULL))
    {
        return -RT_EINVAL;
    }
    if ((data != RT_NULL) && (data_len > bus->info.page_size))
    {
        return -RT_EINVAL;
    }
    if (bus->info.oob_size > SPINAND_MAX_OOB_SIZE)
    {
        return -RT_EINVAL;
    }

    ret = spinand_select_die_for_page(bus, page, &die_page);
    if (ret != RT_EOK)
    {
        return -RT_MTD_EIO;
    }

    if ((spare != RT_NULL) && (spare_len > 0U))
    {
        nu_spinand_oob_pack(&bus->info, bus->oob_buf, spare, spare_len);
    }

    if ((data != RT_NULL) && (data_len > 0U))
    {
        if ((spare != RT_NULL) && (spare_len > 0U))
        {
            if (data_len == bus->info.page_size)
            {
                ret = bus->ops->program_dataload(bus, 0U, data, data_len, bus->oob_buf, bus->info.oob_size);
            }
            else
            {
                ret = bus->ops->program_dataload(bus, 0U, data, data_len, RT_NULL, 0U);
                if (ret == RT_EOK)
                {
                    ret = bus->ops->program_random_dataload(bus, bus->info.page_size, bus->oob_buf, bus->info.oob_size);
                }
            }
        }
        else
        {
            ret = bus->ops->program_dataload(bus, 0U, data, data_len, RT_NULL, 0U);
        }
    }
    else if ((spare != RT_NULL) && (spare_len > 0U))
    {
        /* Load at col=page_size: 0x32 fills unused data bytes 0..page_size-1 with 0xFF */
        ret = bus->ops->program_dataload(bus, bus->info.page_size, RT_NULL, 0U, bus->oob_buf, bus->info.oob_size);
    }
    else
    {
        return -RT_EINVAL;
    }

    if (ret != RT_EOK)
    {
        return -RT_MTD_EIO;
    }

    return bus->ops->program_execute(bus, die_page);
}

rt_err_t nu_spinand_chip_erase_block(nu_spinand_bus_t bus, rt_uint32_t block)
{
    rt_uint32_t page;
    rt_uint32_t die_page = 0U;
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->ops == RT_NULL) || (block >= bus->total_blocks))
    {
        return -RT_EINVAL;
    }

    page = block * bus->info.pages_per_block;
    ret = spinand_select_die_for_page(bus, page, &die_page);
    if (ret != RT_EOK)
    {
        return ret;
    }

    return bus->ops->block_erase(bus, die_page);
}

rt_bool_t nu_spinand_chip_check_bad(nu_spinand_bus_t bus, rt_uint32_t block)
{
    rt_uint32_t base_page;
    rt_uint32_t idx;
    rt_uint8_t cached;

    if ((bus == RT_NULL) || (bus->ops == RT_NULL) || (block >= bus->total_blocks))
    {
        return RT_TRUE;
    }

    cached = spinand_bbt_get(bus, block);
    if (cached == SPINAND_BBT_GOOD)
    {
        return RT_FALSE;
    }
    if (cached == SPINAND_BBT_BAD)
    {
        return RT_TRUE;
    }

    base_page = block * bus->info.pages_per_block;

    /* Check factory bad-block marker at OOB byte 0 of page 0 and page 1 */
    for (idx = 0U; idx < 2U; idx++)
    {
        rt_uint32_t die_page = 0U;
        rt_uint8_t marker = 0U;
        rt_err_t ret;

        if (spinand_select_die_for_page(bus, base_page + idx, &die_page) != RT_EOK)
        {
            return RT_TRUE;
        }

        ret = bus->ops->read_dataload(bus, die_page);
        if ((ret != RT_EOK) && (ret != -RT_MTD_EECC_CORRECT) && (ret != -RT_MTD_EECC))
        {
            return RT_TRUE;
        }

        if (bus->ops->read_normal(bus, bus->info.page_size, &marker, 1U) != RT_EOK)
        {
            return RT_TRUE;
        }

        if (marker != 0xFFU)
        {
            spinand_bbt_set(bus, block, SPINAND_BBT_BAD);
            return RT_TRUE;
        }
    }

    spinand_bbt_set(bus, block, SPINAND_BBT_GOOD);
    return RT_FALSE;
}

rt_err_t nu_spinand_chip_mark_bad(nu_spinand_bus_t bus, rt_uint32_t block)
{
    rt_uint8_t marker[2] = { 0x00U, 0x00U };
    rt_uint32_t page;
    rt_uint32_t die_page = 0U;
    rt_err_t ret;

    if ((bus == RT_NULL) || (bus->ops == RT_NULL) || (block >= bus->total_blocks))
    {
        return -RT_EINVAL;
    }

    (void)nu_spinand_chip_erase_block(bus, block);

    page = block * bus->info.pages_per_block;
    ret = spinand_select_die_for_page(bus, page, &die_page);
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = bus->ops->program_dataload(bus, bus->info.page_size, RT_NULL, 0U, marker, sizeof(marker));
    if (ret != RT_EOK)
    {
        return ret;
    }

    ret = bus->ops->program_execute(bus, die_page);
    /* Always mark RAM BBT bad even if on-flash marker write fails on a dead block */
    spinand_bbt_set(bus, block, SPINAND_BBT_BAD);

    return ret;
}

int nu_spinand_supported_flash_size(void)
{
    return (int)SPINAND_LIST_ELEMENT_NUM;
}

nu_spinand_info_t nu_spinand_info_get(int idx)
{
    if ((idx < 0) || ((rt_size_t)idx >= SPINAND_LIST_ELEMENT_NUM))
    {
        return RT_NULL;
    }

    return &s_spinand_flash_list[idx];
}

static const struct nu_spinand_ops s_spinand_ops_wb = {
    .block_erase = spinand_wb_block_erase,
    .die_select = spinand_wb_die_select,
    .jedecid_get = nu_spinand_jedecid_get,
    .program_dataload = spinand_wb_program_dataload,
    .program_random_dataload = spinand_wb_program_random_dataload,
    .program_execute = spinand_wb_program_execute,
    .read_dataload = spinand_wb_read_dataload,
    .read_quadoutput = spinand_wb_read_quadoutput,
    .read_normal = spinand_wb_read_normal,
};

#endif /* defined(NU_PKG_USING_SPINAND) */
