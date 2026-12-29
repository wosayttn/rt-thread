/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __SPINAND_H__
#define __SPINAND_H__

#include <rtthread.h>
#include <rtdevice.h>
#include <drivers/mtd_nand.h>

#define SPINAND_SPARE_LAYOUT_SIZE 16U
#define SPINAND_MAX_OOB_SIZE      256U
#define SPINAND_ONFI_DESC_SIZE    48U
#define SPINAND_DIE_ID0           0U
#define SPINAND_DIE_ID1           1U

struct nu_spinand_bus;

/* Parsed ONFI Parameter Page subset (ONFI 1.0+) */
struct nu_spinand_onfi_params
{
    rt_uint16_t revision;
    char manufacturer[13];
    char model[21];
    rt_uint8_t jedec_mfr_id;
    rt_uint32_t page_size;
    rt_uint16_t oob_size;
    rt_uint32_t pages_per_block;
    rt_uint32_t blocks_per_lun;
    rt_uint8_t lun_count;
    rt_uint8_t bits_per_cell;
    rt_uint16_t max_bad_blocks_per_lun;
    rt_uint8_t ecc_bits;
    rt_uint8_t copy_index;
    rt_uint16_t crc;
};

/* SPI-NAND flash chip descriptor */
struct nu_spinand_info
{
    rt_uint32_t jedec_id;
    rt_uint16_t page_size;
    rt_uint16_t oob_size;
    rt_uint8_t quad_read_cmd;
    rt_uint8_t dummy_bytes;
    rt_uint32_t blocks_per_die;
    rt_uint32_t pages_per_block;
    rt_uint8_t die_count;
    const char *description;

    /* (offset, len) pairs terminated by (0xFF, 0x00) describing ECC-protected OOB user data */
    rt_uint8_t data_layout[SPINAND_SPARE_LAYOUT_SIZE];
};
typedef const struct nu_spinand_info *nu_spinand_info_t;

struct nu_spinand_ops
{
    rt_err_t (*block_erase)(struct nu_spinand_bus *bus, rt_uint32_t page_addr);
    rt_err_t (*die_select)(struct nu_spinand_bus *bus, rt_uint8_t die_id);
    rt_err_t (*jedecid_get)(struct rt_qspi_device *qspi, rt_uint32_t *jedec_id);
    rt_err_t (*program_dataload)(struct nu_spinand_bus *bus,
                                 rt_uint16_t col_addr,
                                 const rt_uint8_t *data_buf,
                                 rt_uint32_t data_len,
                                 const rt_uint8_t *spare_buf,
                                 rt_uint32_t spare_len);
    rt_err_t (*program_random_dataload)(struct nu_spinand_bus *bus,
                                        rt_uint16_t col_addr,
                                        const rt_uint8_t *buf,
                                        rt_uint32_t len);
    rt_err_t (*program_execute)(struct nu_spinand_bus *bus, rt_uint32_t page_addr);
    rt_err_t (*read_dataload)(struct nu_spinand_bus *bus, rt_uint32_t page_addr);
    rt_err_t (*read_quadoutput)(struct nu_spinand_bus *bus,
                                rt_uint16_t col_addr,
                                rt_uint8_t *buf,
                                rt_uint32_t len);
    rt_err_t (*read_normal)(struct nu_spinand_bus *bus,
                            rt_uint16_t col_addr,
                            rt_uint8_t *buf,
                            rt_uint32_t len);
};
typedef const struct nu_spinand_ops *nu_spinand_ops_t;

struct nu_spinand_bus
{
    struct nu_spinand_info info;
    struct rt_qspi_device *qspi_device;
    nu_spinand_ops_t ops;
    struct rt_mutex lock;
    struct rt_mtd_nand_device *partitions;
    rt_uint32_t partition_num;
    rt_uint8_t *bbt_cache;
    rt_uint8_t *oob_buf;
    rt_uint8_t *move_buf;
    rt_uint8_t active_die;
    rt_uint16_t oob_free;
    rt_uint32_t total_blocks;
    rt_bool_t initialized;
    rt_bool_t onfi_detected;
    char onfi_desc[SPINAND_ONFI_DESC_SIZE];
};
typedef struct nu_spinand_bus *nu_spinand_bus_t;

/* QSPI transport helpers (drv_spinand.c) */
rt_err_t nu_qspi_transfer_message(struct rt_qspi_device *device, struct rt_qspi_message *message);
rt_err_t nu_qspi_send_then_recv(struct rt_qspi_device *device,
                                const void *send_buf,
                                rt_size_t send_length,
                                void *recv_buf,
                                rt_size_t recv_length);
rt_err_t nu_qspi_send(struct rt_qspi_device *device, const void *send_buf, rt_size_t length);

/* Protocol, OOB layout & BBT helpers (spinand.c) */
rt_err_t nu_spinand_bbt_init(nu_spinand_bus_t bus);
void nu_spinand_bbt_deinit(nu_spinand_bus_t bus);
void nu_spinand_bbt_invalidate(nu_spinand_bus_t bus, rt_uint32_t block);
rt_uint16_t nu_spinand_oob_free_size(const struct nu_spinand_info *info);
void nu_spinand_oob_pack(const struct nu_spinand_info *info,
                         rt_uint8_t *raw_oob,
                         const rt_uint8_t *user_oob,
                         rt_uint32_t user_len);
void nu_spinand_oob_unpack(const struct nu_spinand_info *info,
                           const rt_uint8_t *raw_oob,
                           rt_uint8_t *user_oob,
                           rt_uint32_t user_len);
rt_err_t nu_spinand_jedecid_get(struct rt_qspi_device *qspi, rt_uint32_t *jedec_id);
rt_err_t nu_spinand_onfi_read(struct rt_qspi_device *qspi, struct nu_spinand_onfi_params *params);
rt_err_t nu_spinand_param_page_enter(struct rt_qspi_device *qspi, rt_uint8_t *orig_cfg);
rt_err_t nu_spinand_param_page_exit(struct rt_qspi_device *qspi, rt_uint8_t orig_cfg);
rt_err_t nu_spinand_chip_init(nu_spinand_bus_t bus);
rt_err_t nu_spinand_chip_read_page(nu_spinand_bus_t bus,
                                   rt_uint32_t page,
                                   rt_uint8_t *data,
                                   rt_uint32_t data_len,
                                   rt_uint8_t *spare,
                                   rt_uint32_t spare_len);
rt_err_t nu_spinand_chip_write_page(nu_spinand_bus_t bus,
                                    rt_uint32_t page,
                                    const rt_uint8_t *data,
                                    rt_uint32_t data_len,
                                    const rt_uint8_t *spare,
                                    rt_uint32_t spare_len);
rt_err_t nu_spinand_chip_erase_block(nu_spinand_bus_t bus, rt_uint32_t block);
rt_bool_t nu_spinand_chip_check_bad(nu_spinand_bus_t bus, rt_uint32_t block);
rt_err_t nu_spinand_chip_mark_bad(nu_spinand_bus_t bus, rt_uint32_t block);
int nu_spinand_supported_flash_size(void);
nu_spinand_info_t nu_spinand_info_get(int idx);

/* RT-Thread MTD NAND & YAFFS2 registration layer (drv_spinand.c) */
rt_err_t nu_spinand_mtd_register(nu_spinand_bus_t bus,
                                 const char *qspi_dev_name,
                                 struct rt_mtd_nand_device *partitions,
                                 rt_uint32_t partition_num,
                                 const char *name_prefix);
rt_err_t nu_spinand_erase_block_force(struct rt_mtd_nand_device *device, rt_uint32_t block);
rt_err_t nu_spinand_mount_yaffs_partition(const char *dev_name, const char *mount_path);

/* Backward-compatible registration wrapper */
rt_err_t rt_hw_mtd_spinand_register(const char *device_name);

#endif /* __SPINAND_H__ */
