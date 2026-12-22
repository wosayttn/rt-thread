/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __NU_FMINAND_H__
#define __NU_FMINAND_H__

#include <rtthread.h>

#define FMINAND_ID_LEN         5U
#define FMINAND_MAX_PAGE_SIZE  8192U
#define FMINAND_MAX_OOB_SIZE   512U
#define FMINAND_OOB_RSVD_BYTES 4U

struct nu_fminand_chip
{
    rt_uint8_t id[FMINAND_ID_LEN];
    rt_uint32_t page_size;
    rt_uint32_t oob_size;
    rt_uint32_t oob_free;
    rt_uint32_t ecc_bytes;
    rt_uint32_t pages_per_block;
    rt_uint32_t total_blocks;
    rt_uint64_t total_size;
    rt_int32_t bch_algo;
    rt_bool_t row_addr_3byte;
};
typedef struct nu_fminand_chip *nu_fminand_chip_t;

rt_err_t nu_fminand_hw_init(nu_fminand_chip_t chip);
rt_err_t nu_fminand_hw_read_id(rt_uint8_t *id_buf, rt_uint32_t len);
rt_err_t nu_fminand_hw_read_page(const struct nu_fminand_chip *chip,
                                 rt_uint32_t page,
                                 rt_uint8_t *data,
                                 rt_uint32_t data_len,
                                 rt_uint8_t *spare,
                                 rt_uint32_t spare_len);
rt_err_t nu_fminand_hw_write_page(const struct nu_fminand_chip *chip,
                                  rt_uint32_t page,
                                  const rt_uint8_t *data,
                                  rt_uint32_t data_len,
                                  const rt_uint8_t *spare,
                                  rt_uint32_t spare_len);
rt_err_t nu_fminand_hw_write_page_raw(const struct nu_fminand_chip *chip,
                                      rt_uint32_t page,
                                      const rt_uint8_t *data,
                                      rt_uint32_t data_len);
rt_err_t nu_fminand_hw_erase_block(const struct nu_fminand_chip *chip, rt_uint32_t block);
rt_bool_t nu_fminand_hw_check_bad(const struct nu_fminand_chip *chip, rt_uint32_t block);
rt_err_t nu_fminand_hw_mark_badblock(const struct nu_fminand_chip *chip, rt_uint32_t block);

#endif /* __NU_FMINAND_H__ */
