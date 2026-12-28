/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __RAWNAND_H__
#define __RAWNAND_H__

#include <rtthread.h>
#include <drivers/mtd_nand.h>

/* Standard ONFI 1.0+ / Raw NAND command opcodes */
#define RAWNAND_CMD_READ0          0x00U
#define RAWNAND_CMD_READSTART      0x30U
#define RAWNAND_CMD_SEQIN          0x80U
#define RAWNAND_CMD_PAGEPROG       0x10U
#define RAWNAND_CMD_ERASE1         0x60U
#define RAWNAND_CMD_ERASE2         0xD0U
#define RAWNAND_CMD_STATUS         0x70U
#define RAWNAND_CMD_READID         0x90U
#define RAWNAND_CMD_PARAM          0xECU
#define RAWNAND_CMD_RESET          0xFFU

#define RAWNAND_STATUS_FAIL        0x01U
#define RAWNAND_STATUS_WP          0x80U

#define RAWNAND_ID_LEN             5U
#define RAWNAND_VENDOR_LEN         12U
#define RAWNAND_MODEL_LEN          20U
#define RAWNAND_MAX_PAGE_SIZE      8192U
#define RAWNAND_MAX_OOB_SIZE       512U
#define RAWNAND_OOB_RSVD_BYTES     4U
#define RAWNAND_ONFI_PARAM_LEN     256U

struct nu_rawnand_bus;

struct nu_rawnand_chip
{
    rt_uint8_t id[RAWNAND_ID_LEN];
    char vendor[RAWNAND_VENDOR_LEN + 1U];
    char model[RAWNAND_MODEL_LEN + 1U];
    rt_uint32_t page_size;
    rt_uint32_t oob_size;
    rt_uint32_t oob_free;
    rt_uint32_t ecc_bytes;
    rt_uint32_t pages_per_block;
    rt_uint32_t total_blocks;
    rt_uint64_t total_size;
    rt_int32_t bch_algo;
    rt_bool_t row_addr_3byte;
    rt_bool_t is_onfi;
};
typedef struct nu_rawnand_chip *nu_rawnand_chip_t;

struct nu_rawnand_ops
{
    void (*select_cs)(struct nu_rawnand_bus *bus, rt_int32_t cs);
    rt_err_t (*wait_ready)(struct nu_rawnand_bus *bus);
    void (*send_cmd)(struct nu_rawnand_bus *bus, rt_uint8_t cmd);
    void (*send_addr)(struct nu_rawnand_bus *bus,
                      rt_int32_t column,
                      rt_int32_t page,
                      rt_bool_t row_addr_3byte);
    void (*read_buf_pio)(struct nu_rawnand_bus *bus, rt_uint8_t *buf, rt_uint32_t len);
    void (*write_buf_pio)(struct nu_rawnand_bus *bus, const rt_uint8_t *buf, rt_uint32_t len);
    rt_err_t (*configure_bch)(struct nu_rawnand_bus *bus, nu_rawnand_chip_t chip);
    rt_err_t (*read_page_hwecc)(struct nu_rawnand_bus *bus,
                                rt_uint32_t page,
                                rt_uint8_t *data,
                                rt_uint32_t data_len,
                                rt_uint8_t *spare,
                                rt_uint32_t spare_len);
    rt_err_t (*write_page_hwecc)(struct nu_rawnand_bus *bus,
                                 rt_uint32_t page,
                                 const rt_uint8_t *data,
                                 rt_uint32_t data_len,
                                 const rt_uint8_t *spare,
                                 rt_uint32_t spare_len);
};
typedef const struct nu_rawnand_ops *nu_rawnand_ops_t;

struct nu_rawnand_bus
{
    nu_rawnand_ops_t ops;
    struct nu_rawnand_chip chip;
    struct rt_mutex lock;
    struct rt_mtd_nand_device *partitions;
    rt_uint32_t partition_num;
    rt_uint8_t *bbt_cache;
    rt_uint8_t *move_buf;
    void *hw_ctx;
    rt_bool_t initialized;
};
typedef struct nu_rawnand_bus *nu_rawnand_bus_t;

/* Protocol & ONFI/JEDEC identification helpers (rawnand.c) */
rt_err_t nu_rawnand_bbt_init(nu_rawnand_bus_t bus);
void nu_rawnand_bbt_deinit(nu_rawnand_bus_t bus);
void nu_rawnand_bbt_invalidate(nu_rawnand_bus_t bus, rt_uint32_t block);
rt_err_t nu_rawnand_chip_reset(nu_rawnand_bus_t bus);
rt_err_t nu_rawnand_chip_read_id(nu_rawnand_bus_t bus, rt_uint8_t *id_buf, rt_uint32_t len);
rt_err_t nu_rawnand_chip_detect(nu_rawnand_bus_t bus);
rt_err_t nu_rawnand_read_oob_raw(nu_rawnand_bus_t bus,
                                 rt_uint32_t page,
                                 rt_uint8_t *oob_buf,
                                 rt_uint32_t len);
rt_err_t nu_rawnand_write_oob_raw(nu_rawnand_bus_t bus,
                                  rt_uint32_t page,
                                  const rt_uint8_t *oob_buf,
                                  rt_uint32_t len);
rt_err_t nu_rawnand_chip_erase_block(nu_rawnand_bus_t bus, rt_uint32_t block);
rt_bool_t nu_rawnand_chip_check_bad(nu_rawnand_bus_t bus, rt_uint32_t block);
rt_err_t nu_rawnand_chip_mark_bad(nu_rawnand_bus_t bus, rt_uint32_t block);
rt_err_t nu_rawnand_chip_write_page_raw(nu_rawnand_bus_t bus,
                                        rt_uint32_t page,
                                        const rt_uint8_t *data,
                                        rt_uint32_t data_len);
rt_bool_t nu_rawnand_is_buf_all_ff(const rt_uint8_t *buf, rt_uint32_t len);

/* RT-Thread MTD NAND & YAFFS2 registration layer (drv_rawnand.c) */
rt_err_t nu_rawnand_mtd_register(nu_rawnand_bus_t bus,
                                 struct rt_mtd_nand_device *partitions,
                                 rt_uint32_t partition_num,
                                 const char *name_prefix);
rt_err_t nu_rawnand_erase_block_force(struct rt_mtd_nand_device *device, rt_uint32_t block);
rt_err_t nu_rawnand_write_page_raw(struct rt_mtd_nand_device *device,
                                   rt_off_t page,
                                   const rt_uint8_t *data,
                                   rt_uint32_t data_len);
rt_err_t nu_rawnand_mount_yaffs_partition(const char *dev_name, const char *mount_path);

#endif /* __RAWNAND_H__ */
