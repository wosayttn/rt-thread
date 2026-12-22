/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(BSP_USING_FMINAND) && defined(RT_USING_MTD_NAND)

#include "N9H30.h"
#include "drv_sys.h"
#include "nu_fminand.h"
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.fminand"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* Standard ONFI / Raw NAND command opcodes */
#define FMINAND_CMD_READ0       0x00U
#define FMINAND_CMD_READSTART   0x30U
#define FMINAND_CMD_SEQIN       0x80U
#define FMINAND_CMD_PAGEPROG    0x10U
#define FMINAND_CMD_ERASE1      0x60U
#define FMINAND_CMD_ERASE2      0xD0U
#define FMINAND_CMD_STATUS      0x70U
#define FMINAND_CMD_READID      0x90U
#define FMINAND_CMD_PARAM       0xECU
#define FMINAND_CMD_RESET       0xFFU

#define FMINAND_STATUS_FAIL     0x01U
#define FMINAND_STATUS_WP       0x80U

/* N9H30 FMI NAND register bit definitions */
#define FMI_CTL_NAND_EN         0x00000008UL
#define FMI_DMACTL_EN_RST       0x00000003UL
#define FMI_DMACTL_SWRST        0x00000002UL
#define FMI_DMACTL_BUSY         0x00000200UL

#define NANDCTL_SWRST           0x00000001UL
#define NANDCTL_DREAD           0x00000002UL
#define NANDCTL_DWRITE          0x00000004UL
#define NANDCTL_REDUN_AUTO_WEN  0x00000010UL
#define NANDCTL_ECC_CHK         0x00000080UL
#define NANDCTL_PROT_3BEN       0x00000100UL
#define NANDCTL_PSIZE_MSK       0x00030000UL
#define NANDCTL_PSIZE_2K        0x00010000UL
#define NANDCTL_PSIZE_4K        0x00020000UL
#define NANDCTL_PSIZE_8K        0x00030000UL
#define NANDCTL_BCH_MSK         0x007C0000UL
#define NANDCTL_BCH_T24         0x00040000UL
#define NANDCTL_BCH_T4          0x00080000UL
#define NANDCTL_BCH_T8          0x00100000UL
#define NANDCTL_BCH_T12         0x00200000UL
#define NANDCTL_BCH_T15         0x00400000UL
#define NANDCTL_ECC_EN          0x00800000UL
#define NANDCTL_CS_MSK          0x06000000UL
#define NANDCTL_CS0_ACT         0x04000000UL

#define NANDINTSTS_DMA_IF       0x00000001UL
#define NANDINTSTS_ECC_FLD_IF   0x00000004UL
#define NANDINTSTS_RB0_IF       0x00000400UL
#define NANDINTSTS_RB0_STS      0x00040000UL

#define NANDADDR_ENDADDR        0x80000000UL
#define NANDECTL_WP_DISABLE     0x00000001UL
#define NAND_DEFAULT_TIMING     0x00020305UL

#define BCH_PADDING_512         32U
#define BCH_PADDING_1024        64U
#define BCH_PARITY_T4           8U
#define BCH_PARITY_T8           15U
#define BCH_PARITY_T12          23U
#define BCH_PARITY_T15          29U
#define BCH_PARITY_T24          45U

#define FMINAND_TIMEOUT_LOOPS   500000U
#define ONFI_PARAM_PAGE_LEN     256U

/* Types / Structures --------------------------------------------------------*/
struct fminand_dev_size_entry
{
    rt_uint8_t dev_id;
    rt_uint32_t size_mb;
};

struct fminand_bch_field_cfg
{
    rt_uint32_t field_len;
    rt_uint32_t padding_len;
    rt_uint32_t parity_len;
    rt_uint32_t total_fields;
};

/* Static Variables ----------------------------------------------------------*/
rt_align(32) static rt_uint8_t s_dma_buf[FMINAND_MAX_PAGE_SIZE];

static const rt_uint32_t s_bch_algo_reg[5] =
{
    NANDCTL_BCH_T4,
    NANDCTL_BCH_T8,
    NANDCTL_BCH_T12,
    NANDCTL_BCH_T15,
    NANDCTL_BCH_T24
};

/* Total parity bytes per page for {2K, 4K, 8K} x {T4, T8, T12, T15, T24} */
static const rt_uint32_t s_bch_total_parity[3][5] =
{
    { 32U,  60U,  92U, 116U,  90U },
    { 64U, 120U, 184U, 232U, 180U },
    { 128U, 240U, 368U, 464U, 360U }
};

static const struct fminand_dev_size_entry s_nand_size_table[] =
{
    { 0xA1U, 128U  }, { 0xF1U, 128U  }, { 0xB1U, 128U  }, { 0xC1U, 128U  }, { 0xD1U, 128U  },
    { 0xAAU, 256U  }, { 0xDAU, 256U  }, { 0xBAU, 256U  }, { 0xCAU, 256U  },
    { 0xACU, 512U  }, { 0xDCU, 512U  }, { 0xBCU, 512U  }, { 0xCCU, 512U  },
    { 0xA3U, 1024U }, { 0xD3U, 1024U }, { 0xB3U, 1024U }, { 0xC3U, 1024U },
    { 0xA5U, 2048U }, { 0xD5U, 2048U }, { 0xB5U, 2048U }, { 0xC5U, 2048U }
};

/* Functions Implementation --------------------------------------------------*/
static void fminand_select_cs0(void)
{
    outpw(REG_NANDCTL, (inpw(REG_NANDCTL) & ~NANDCTL_CS_MSK) | NANDCTL_CS0_ACT);
}

static rt_err_t fminand_wait_ready(void)
{
    rt_uint32_t loops = FMINAND_TIMEOUT_LOOPS;

    while ((inpw(REG_NANDINTSTS) & NANDINTSTS_RB0_STS) == 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
        rt_hw_us_delay(1);
    }

    return RT_EOK;
}

static rt_err_t fminand_reset_chip(void)
{
    fminand_select_cs0();
    outpw(REG_NANDINTSTS, NANDINTSTS_RB0_IF);
    outpw(REG_NANDCMD, FMINAND_CMD_RESET);
    rt_hw_us_delay(5);

    return fminand_wait_ready();
}

static void fminand_send_addr(rt_int32_t column, rt_int32_t page, rt_bool_t row_3byte)
{
    if (column >= 0)
    {
        outpw(REG_NANDADDR, (rt_uint32_t)column & 0xFFU);
        if (page >= 0)
        {
            outpw(REG_NANDADDR, ((rt_uint32_t)column >> 8) & 0xFFU);
        }
        else
        {
            outpw(REG_NANDADDR, (((rt_uint32_t)column >> 8) & 0xFFU) | NANDADDR_ENDADDR);
        }
    }

    if (page >= 0)
    {
        outpw(REG_NANDADDR, (rt_uint32_t)page & 0xFFU);
        if (row_3byte)
        {
            outpw(REG_NANDADDR, ((rt_uint32_t)page >> 8) & 0xFFU);
            outpw(REG_NANDADDR, (((rt_uint32_t)page >> 16) & 0xFFU) | NANDADDR_ENDADDR);
        }
        else
        {
            outpw(REG_NANDADDR, (((rt_uint32_t)page >> 8) & 0xFFU) | NANDADDR_ENDADDR);
        }
    }
}

static void fminand_read_pio(rt_uint8_t *buf, rt_uint32_t len)
{
    rt_uint32_t i;

    for (i = 0U; i < len; i++)
    {
        buf[i] = (rt_uint8_t)inpw(REG_NANDDATA);
    }
}

static void fminand_write_pio(const rt_uint8_t *buf, rt_uint32_t len)
{
    rt_uint32_t i;

    for (i = 0U; i < len; i++)
    {
        outpw(REG_NANDDATA, buf[i]);
    }
}

static rt_uint8_t fminand_read_status(void)
{
    outpw(REG_NANDCMD, FMINAND_CMD_STATUS);
    return (rt_uint8_t)inpw(REG_NANDDATA);
}

static rt_uint32_t fminand_get_le32(const rt_uint8_t *p)
{
    return (rt_uint32_t)p[0] |
           ((rt_uint32_t)p[1] << 8) |
           ((rt_uint32_t)p[2] << 16) |
           ((rt_uint32_t)p[3] << 24);
}

static rt_uint16_t fminand_get_le16(const rt_uint8_t *p)
{
    return (rt_uint16_t)((rt_uint16_t)p[0] | ((rt_uint16_t)p[1] << 8));
}

static rt_err_t fminand_try_parse_onfi(nu_fminand_chip_t chip)
{
    rt_uint8_t sig[4];
    rt_uint8_t param[ONFI_PARAM_PAGE_LEN];
    rt_uint32_t lun_blocks;
    rt_uint32_t lun_cnt;

    fminand_select_cs0();
    outpw(REG_NANDCMD, FMINAND_CMD_READID);
    outpw(REG_NANDADDR, 0x20U | NANDADDR_ENDADDR);
    fminand_read_pio(sig, sizeof(sig));

    if ((sig[0] != 'O') || (sig[1] != 'N') || (sig[2] != 'F') || (sig[3] != 'I'))
    {
        return -RT_ENOSYS;
    }

    outpw(REG_NANDCMD, FMINAND_CMD_PARAM);
    outpw(REG_NANDADDR, 0x00U | NANDADDR_ENDADDR);
    rt_hw_us_delay(10);
    if (fminand_wait_ready() != RT_EOK)
    {
        return -RT_ETIMEOUT;
    }

    fminand_read_pio(param, sizeof(param));
    if ((param[0] != 'O') || (param[1] != 'N') || (param[2] != 'F') || (param[3] != 'I'))
    {
        return -RT_ERROR;
    }

    chip->page_size       = fminand_get_le32(&param[80]);
    chip->oob_size        = fminand_get_le16(&param[84]);
    chip->pages_per_block = fminand_get_le32(&param[92]);
    lun_blocks            = fminand_get_le32(&param[96]);
    lun_cnt               = (param[100] > 0U) ? param[100] : 1U;
    chip->total_blocks    = lun_blocks * lun_cnt;
    chip->total_size      = (rt_uint64_t)chip->total_blocks *
                            (rt_uint64_t)chip->pages_per_block *
                            (rt_uint64_t)chip->page_size;

    return RT_EOK;
}

static rt_err_t fminand_parse_ext_id(nu_fminand_chip_t chip)
{
    rt_size_t i;
    rt_uint32_t size_mb = 0U;
    rt_uint32_t block_size;
    rt_uint8_t ext = chip->id[3];

    for (i = 0U; i < sizeof(s_nand_size_table) / sizeof(s_nand_size_table[0]); i++)
    {
        if (s_nand_size_table[i].dev_id == chip->id[1])
        {
            size_mb = s_nand_size_table[i].size_mb;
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

static rt_int32_t fminand_get_page_size_idx(rt_uint32_t page_size)
{
    if (page_size == 2048U)
    {
        return 0;
    }
    if (page_size == 4096U)
    {
        return 1;
    }
    if (page_size == 8192U)
    {
        return 2;
    }

    return -1;
}

static void fminand_apply_pwron_overrides(nu_fminand_chip_t chip)
{
    rt_uint32_t pwron = inpw(REG_SYS_PWRON);

    if ((pwron & 0x0300UL) != 0x0300UL)
    {
        switch (pwron & 0x0300UL)
        {
        case 0x0000UL:
            chip->bch_algo = 2;
            break;
        case 0x0100UL:
            chip->bch_algo = 3;
            break;
        case 0x0200UL:
            chip->bch_algo = 4;
            break;
        default:
            break;
        }
    }

    if ((pwron & 0x00C0UL) != 0x00C0UL)
    {
        switch (pwron & 0x00C0UL)
        {
        case 0x0000UL:
            chip->page_size = 2048U;
            chip->oob_size  = s_bch_total_parity[0][chip->bch_algo] + 8U;
            break;
        case 0x0040UL:
            chip->page_size = 4096U;
            chip->oob_size  = s_bch_total_parity[1][chip->bch_algo] + 8U;
            break;
        case 0x0080UL:
            chip->page_size = 8192U;
            chip->oob_size  = s_bch_total_parity[2][chip->bch_algo] + 8U;
            break;
        default:
            break;
        }
    }
}

static rt_err_t fminand_configure_bch(nu_fminand_chip_t chip)
{
    rt_int32_t psize_idx;
    rt_uint32_t psize_reg;
    rt_uint32_t ctl;

    psize_idx = fminand_get_page_size_idx(chip->page_size);
    if (psize_idx < 0)
    {
        LOG_E("Unsupported NAND page size: %u", chip->page_size);
        return -RT_EINVAL;
    }

    chip->bch_algo = psize_idx;
    fminand_apply_pwron_overrides(chip);

    psize_idx = fminand_get_page_size_idx(chip->page_size);
    if (psize_idx < 0)
    {
        return -RT_EINVAL;
    }

    chip->ecc_bytes = s_bch_total_parity[psize_idx][chip->bch_algo];
    if (chip->oob_size <= (chip->ecc_bytes + FMINAND_OOB_RSVD_BYTES))
    {
        LOG_E("OOB size %u too small for ECC (%u bytes)", chip->oob_size, chip->ecc_bytes);
        return -RT_EINVAL;
    }

    chip->oob_free       = chip->oob_size - chip->ecc_bytes - FMINAND_OOB_RSVD_BYTES;
    chip->row_addr_3byte = (chip->total_size > (128ULL << 20)) ? RT_TRUE : RT_FALSE;
    psize_reg            = (rt_uint32_t)(psize_idx + 1) << 16;

    outpw(REG_NANDRACTL, chip->oob_size);

    ctl = inpw(REG_NANDCTL);
    ctl &= ~(NANDCTL_PSIZE_MSK | NANDCTL_BCH_MSK);
    ctl |= psize_reg | s_bch_algo_reg[chip->bch_algo];
    ctl |= NANDCTL_PROT_3BEN | NANDCTL_REDUN_AUTO_WEN | NANDCTL_ECC_EN | NANDCTL_ECC_CHK;
    outpw(REG_NANDCTL, ctl);

    return RT_EOK;
}

static rt_err_t fminand_get_bch_field_cfg(struct fminand_bch_field_cfg *cfg)
{
    rt_uint32_t ctl = inpw(REG_NANDCTL);
    rt_uint32_t page_bytes;

    switch (ctl & NANDCTL_BCH_MSK)
    {
    case NANDCTL_BCH_T24:
        cfg->field_len   = 1024U;
        cfg->padding_len = BCH_PADDING_1024;
        cfg->parity_len  = BCH_PARITY_T24;
        break;
    case NANDCTL_BCH_T15:
        cfg->field_len   = 512U;
        cfg->padding_len = BCH_PADDING_512;
        cfg->parity_len  = BCH_PARITY_T15;
        break;
    case NANDCTL_BCH_T12:
        cfg->field_len   = 512U;
        cfg->padding_len = BCH_PADDING_512;
        cfg->parity_len  = BCH_PARITY_T12;
        break;
    case NANDCTL_BCH_T8:
        cfg->field_len   = 512U;
        cfg->padding_len = BCH_PADDING_512;
        cfg->parity_len  = BCH_PARITY_T8;
        break;
    case NANDCTL_BCH_T4:
        cfg->field_len   = 512U;
        cfg->padding_len = BCH_PADDING_512;
        cfg->parity_len  = BCH_PARITY_T4;
        break;
    default:
        return -RT_EINVAL;
    }

    switch (ctl & NANDCTL_PSIZE_MSK)
    {
    case NANDCTL_PSIZE_8K:
        page_bytes = 8192U;
        break;
    case NANDCTL_PSIZE_4K:
        page_bytes = 4096U;
        break;
    case NANDCTL_PSIZE_2K:
        page_bytes = 2048U;
        break;
    default:
        page_bytes = 512U;
        break;
    }

    cfg->total_fields = page_bytes / cfg->field_len;
    return RT_EOK;
}

static void fminand_apply_single_err(const struct fminand_bch_field_cfg *cfg,
                                     rt_uint32_t field_idx,
                                     rt_uint32_t err_addr,
                                     rt_uint8_t err_mask,
                                     rt_uint8_t *field_buf)
{
    volatile rt_uint8_t *smra = (volatile rt_uint8_t *)REG_NANDRA0;
    rt_uint32_t smra_ofs;
    rt_uint32_t parity_base;

    if (err_addr < cfg->field_len)
    {
        field_buf[err_addr] ^= err_mask;
        return;
    }

    if (err_addr < (cfg->field_len + 3U))
    {
        smra_ofs = (err_addr - cfg->field_len) + (cfg->parity_len * (field_idx - 1U));
        smra[smra_ofs] ^= err_mask;
        return;
    }

    smra_ofs = err_addr - (cfg->field_len + cfg->padding_len - cfg->parity_len);
    parity_base = (inpw(REG_NANDRACTL) & 0x1FFU) - (cfg->parity_len * cfg->total_fields);
    smra[parity_base + (cfg->parity_len * (field_idx - 1U)) + smra_ofs] ^= err_mask;
}

static void fminand_correct_field(rt_uint32_t field_idx, rt_uint32_t err_cnt, rt_uint8_t *page_buf)
{
    struct fminand_bch_field_cfg cfg;
    rt_uint8_t err_data[24];
    rt_uint32_t err_addr[24];
    rt_uint32_t reg_cnt;
    rt_uint32_t i;
    rt_uint8_t *field_buf;

    if (fminand_get_bch_field_cfg(&cfg) != RT_EOK)
    {
        return;
    }

    if (err_cnt > 24U)
    {
        err_cnt = 24U;
    }

    reg_cnt = (err_cnt / 4U) + 1U;
    if (reg_cnt > 6U)
    {
        reg_cnt = 6U;
    }
    for (i = 0U; i < reg_cnt; i++)
    {
        rt_uint32_t val = inpw(REG_NANDECCED0 + (i * 4U));
        err_data[i * 4U + 0U] = (rt_uint8_t)(val & 0xFFU);
        err_data[i * 4U + 1U] = (rt_uint8_t)((val >> 8) & 0xFFU);
        err_data[i * 4U + 2U] = (rt_uint8_t)((val >> 16) & 0xFFU);
        err_data[i * 4U + 3U] = (rt_uint8_t)((val >> 24) & 0xFFU);
    }

    reg_cnt = (err_cnt / 2U) + 1U;
    if (reg_cnt > 12U)
    {
        reg_cnt = 12U;
    }
    for (i = 0U; i < reg_cnt; i++)
    {
        rt_uint32_t val = inpw(REG_NANDECCEA0 + (i * 4U));
        err_addr[i * 2U + 0U] = val & 0x07FFU;
        err_addr[i * 2U + 1U] = (val >> 16) & 0x07FFU;
    }

    field_buf = page_buf + ((field_idx - 1U) * cfg.field_len);
#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, field_buf, (int)cfg.field_len);
#endif

    for (i = 0U; i < err_cnt; i++)
    {
        fminand_apply_single_err(&cfg, field_idx, err_addr[i], err_data[i], field_buf);
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, field_buf, (int)cfg.field_len);
#endif
}

static rt_int32_t fminand_parse_ecc_group(rt_uint32_t group_idx,
                                          rt_uint32_t status,
                                          rt_uint8_t *dma_buf)
{
    rt_uint32_t sub_idx;
    rt_int32_t corrected = 0;

    for (sub_idx = 1U; sub_idx <= 4U; sub_idx++)
    {
        rt_uint32_t fld_stat = status & 0x03U;
        if (fld_stat == 0x01U)
        {
            rt_uint32_t cnt = (status >> 2) & 0x1FU;
            fminand_correct_field((group_idx * 4U) + sub_idx, cnt, dma_buf);
            corrected += (rt_int32_t)cnt;
        }
        else if (fld_stat != 0x00U)
        {
            return -1;
        }
        status >>= 8;
    }

    return corrected;
}

static rt_int32_t fminand_poll_bch_status(rt_uint32_t page_size, rt_uint8_t *dma_buf)
{
    rt_uint32_t field_groups;
    rt_uint32_t group_idx;
    rt_int32_t corrected = 0;

    if ((inpw(REG_NANDINTSTS) & NANDINTSTS_ECC_FLD_IF) == 0U)
    {
        return 0;
    }

    field_groups = ((inpw(REG_NANDCTL) & NANDCTL_BCH_MSK) == NANDCTL_BCH_T24) ?
                   (page_size / 1024U) : (page_size / 512U);
    field_groups = (field_groups < 4U) ? 1U : (field_groups / 4U);

    for (group_idx = 0U; group_idx < field_groups; group_idx++)
    {
        rt_uint32_t status = inpw(REG_NANDECCES0 + (group_idx * 4U));
        rt_int32_t grp_ret;

        if (status == 0U)
        {
            continue;
        }

        grp_ret = fminand_parse_ecc_group(group_idx, status, dma_buf);
        if (grp_ret < 0)
        {
            return -1;
        }
        corrected += grp_ret;
    }

    return corrected;
}

static rt_err_t fminand_prepare_dmac(const struct nu_fminand_chip *chip, rt_bool_t enable_ecc)
{
    rt_uint32_t loops = FMINAND_TIMEOUT_LOOPS;

    while ((inpw(REG_FMI_DMACTL) & FMI_DMACTL_BUSY) != 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
    }

    outpw(REG_FMI_DMACTL, inpw(REG_FMI_DMACTL) | FMI_DMACTL_EN_RST);
    loops = FMINAND_TIMEOUT_LOOPS;
    while ((inpw(REG_FMI_DMACTL) & FMI_DMACTL_SWRST) != 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
    }

    outpw(REG_NANDINTSTS, NANDINTSTS_DMA_IF | NANDINTSTS_ECC_FLD_IF | NANDINTSTS_RB0_IF);
    outpw(REG_NANDINTEN, inpw(REG_NANDINTEN) & ~(NANDINTSTS_DMA_IF | NANDINTSTS_ECC_FLD_IF));
    outpw(REG_FMI_DMASA, (rt_uint32_t)s_dma_buf);
    outpw(REG_FMI_DMAINTEN, 0x01U);
    outpw(REG_NANDRACTL, chip->oob_size);

    if (enable_ecc && (chip->bch_algo >= 0))
    {
        outpw(REG_NANDCTL, (inpw(REG_NANDCTL) & ~NANDCTL_BCH_MSK) | s_bch_algo_reg[chip->bch_algo]);
        outpw(REG_NANDCTL, inpw(REG_NANDCTL) | NANDCTL_ECC_EN | NANDCTL_ECC_CHK);
    }
    else
    {
        outpw(REG_NANDCTL, inpw(REG_NANDCTL) & ~(NANDCTL_ECC_EN | NANDCTL_ECC_CHK));
    }

    fminand_select_cs0();
    return RT_EOK;
}

static void fminand_abort_dmac(void)
{
    rt_uint32_t loops = FMINAND_TIMEOUT_LOOPS;

    outpw(REG_NANDINTSTS, NANDINTSTS_ECC_FLD_IF | NANDINTSTS_DMA_IF);
    outpw(REG_FMI_DMACTL, FMI_DMACTL_EN_RST);
    outpw(REG_NANDCTL, inpw(REG_NANDCTL) | NANDCTL_SWRST);

    while ((inpw(REG_NANDCTL) & NANDCTL_SWRST) != 0U)
    {
        if (--loops == 0U)
        {
            break;
        }
    }
}

static rt_err_t fminand_wait_dma_read_ecc(rt_uint32_t page_size)
{
    rt_uint32_t loops = FMINAND_TIMEOUT_LOOPS;

    do
    {
        rt_int32_t stat = fminand_poll_bch_status(page_size, s_dma_buf);
        if (stat < 0)
        {
            fminand_abort_dmac();
            return -RT_EIO;
        }
        if (stat > 0)
        {
            outpw(REG_NANDINTSTS, NANDINTSTS_ECC_FLD_IF);
        }
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
    }
    while (((inpw(REG_NANDINTSTS) & NANDINTSTS_DMA_IF) == 0U) ||
           ((inpw(REG_NANDINTSTS) & NANDINTSTS_ECC_FLD_IF) != 0U));

    return RT_EOK;
}

static rt_err_t fminand_wait_dma_done(void)
{
    rt_uint32_t loops = FMINAND_TIMEOUT_LOOPS;

    while ((inpw(REG_NANDINTSTS) & NANDINTSTS_DMA_IF) == 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
    }

    return RT_EOK;
}

static rt_err_t fminand_dma_read(const struct nu_fminand_chip *chip,
                                 rt_uint8_t *dst,
                                 rt_uint32_t copy_len,
                                 rt_bool_t enable_ecc)
{
    rt_err_t err;

    err = fminand_prepare_dmac(chip, enable_ecc);
    if (err != RT_EOK)
    {
        return err;
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, s_dma_buf, (int)chip->page_size);
#endif

    outpw(REG_NANDCTL, inpw(REG_NANDCTL) | NANDCTL_DREAD);

    err = enable_ecc ? fminand_wait_dma_read_ecc(chip->page_size) : fminand_wait_dma_done();
    if (err != RT_EOK)
    {
        return err;
    }

    outpw(REG_NANDINTSTS, NANDINTSTS_DMA_IF);

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, s_dma_buf, (int)chip->page_size);
#endif
    if ((dst != RT_NULL) && (copy_len > 0U))
    {
        rt_memcpy(dst, s_dma_buf, copy_len);
    }

    return RT_EOK;
}

static rt_err_t fminand_dma_write(const struct nu_fminand_chip *chip,
                                  const rt_uint8_t *src,
                                  rt_uint32_t src_len)
{
    rt_err_t err;
    rt_uint32_t ra0;
    rt_uint32_t loops = FMINAND_TIMEOUT_LOOPS;

    err = fminand_prepare_dmac(chip, RT_TRUE);
    if (err != RT_EOK)
    {
        return err;
    }

    if (src_len < chip->page_size)
    {
        rt_memset(s_dma_buf, 0xFF, chip->page_size);
    }
    if ((src != RT_NULL) && (src_len > 0U))
    {
        rt_memcpy(s_dma_buf, src, src_len);
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, s_dma_buf, (int)chip->page_size);
#endif

    /* Clear SMRA bytes 2..3 to mark this page as programmed (non-blank) */
    ra0 = inpw(REG_NANDRA0);
    if ((ra0 & 0xFF000000UL) == 0xFF000000UL)
    {
        ra0 &= ~0xFF000000UL;
    }
    if ((ra0 & 0x00FF0000UL) == 0x00FF0000UL)
    {
        ra0 &= ~0x00FF0000UL;
    }
    outpw(REG_NANDRA0, ra0);

    outpw(REG_NANDCTL, inpw(REG_NANDCTL) | NANDCTL_DWRITE);
    while ((inpw(REG_NANDINTSTS) & NANDINTSTS_DMA_IF) == 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
    }
    outpw(REG_NANDINTSTS, NANDINTSTS_DMA_IF);

    return RT_EOK;
}

static rt_err_t fminand_read_oob_raw(const struct nu_fminand_chip *chip,
                                     rt_uint32_t page,
                                     rt_uint8_t *oob_buf)
{
    fminand_select_cs0();
    outpw(REG_NANDCMD, FMINAND_CMD_READ0);
    fminand_send_addr((rt_int32_t)chip->page_size, (rt_int32_t)page, chip->row_addr_3byte);
    outpw(REG_NANDCMD, FMINAND_CMD_READSTART);

    if (fminand_wait_ready() != RT_EOK)
    {
        return -RT_ETIMEOUT;
    }

    fminand_read_pio(oob_buf, chip->oob_size);
    return RT_EOK;
}

static rt_err_t fminand_write_oob_raw(const struct nu_fminand_chip *chip,
                                      rt_uint32_t page,
                                      const rt_uint8_t *oob_buf,
                                      rt_uint32_t len)
{
    rt_err_t err;
    rt_uint8_t status;

    fminand_select_cs0();
    outpw(REG_NANDCMD, FMINAND_CMD_SEQIN);
    fminand_send_addr((rt_int32_t)chip->page_size, (rt_int32_t)page, chip->row_addr_3byte);
    fminand_write_pio(oob_buf, len);
    outpw(REG_NANDCMD, FMINAND_CMD_PAGEPROG);

    err = fminand_wait_ready();
    if (err != RT_EOK)
    {
        return err;
    }

    status = fminand_read_status();
    if ((status & FMINAND_STATUS_FAIL) != 0U)
    {
        return -RT_EIO;
    }

    return RT_EOK;
}

static rt_bool_t fminand_is_buf_all_ff(const rt_uint8_t *buf, rt_uint32_t len)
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

rt_err_t nu_fminand_hw_read_id(rt_uint8_t *id_buf, rt_uint32_t len)
{
    if ((id_buf == RT_NULL) || (len == 0U))
    {
        return -RT_EINVAL;
    }

    fminand_select_cs0();
    outpw(REG_NANDCMD, FMINAND_CMD_READID);
    outpw(REG_NANDADDR, 0x00U | NANDADDR_ENDADDR);
    fminand_read_pio(id_buf, len);

    if (((id_buf[0] == 0x00U) || (id_buf[0] == 0xFFU)) &&
        ((len < 2U) || (id_buf[1] == 0x00U) || (id_buf[1] == 0xFFU)))
    {
        return -RT_EIO;
    }

    return RT_EOK;
}

rt_err_t nu_fminand_hw_init(nu_fminand_chip_t chip)
{
    rt_err_t err;
    rt_uint32_t loops = FMINAND_TIMEOUT_LOOPS;

    if (chip == RT_NULL)
    {
        return -RT_EINVAL;
    }

    rt_memset(chip, 0, sizeof(*chip));

    nu_sys_ipclk_enable(FMICKEN);
    nu_sys_ipclk_enable(NANDCKEN);

    outpw(REG_FMI_CTL, FMI_CTL_NAND_EN);
    outpw(REG_NANDTMCTL, NAND_DEFAULT_TIMING);
    fminand_select_cs0();
    outpw(REG_NANDECTL, NANDECTL_WP_DISABLE);

    outpw(REG_NANDCTL, inpw(REG_NANDCTL) | NANDCTL_SWRST);
    while ((inpw(REG_NANDCTL) & NANDCTL_SWRST) != 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
    }

    err = fminand_reset_chip();
    if (err != RT_EOK)
    {
        return err;
    }

    err = nu_fminand_hw_read_id(chip->id, FMINAND_ID_LEN);
    if (err != RT_EOK)
    {
        LOG_E("No Raw NAND flash detected on FMI.");
        return err;
    }

    err = fminand_try_parse_onfi(chip);
    if (err != RT_EOK)
    {
        err = fminand_parse_ext_id(chip);
    }
    if (err != RT_EOK)
    {
        LOG_E("Unsupported NAND ID: %02x %02x %02x %02x",
              chip->id[0], chip->id[1], chip->id[2], chip->id[3]);
        return err;
    }

    return fminand_configure_bch(chip);
}

rt_err_t nu_fminand_hw_read_page(const struct nu_fminand_chip *chip,
                                 rt_uint32_t page,
                                 rt_uint8_t *data,
                                 rt_uint32_t data_len,
                                 rt_uint8_t *spare,
                                 rt_uint32_t spare_len)
{
    rt_uint8_t oob_buf[FMINAND_MAX_OOB_SIZE];
    rt_err_t err;

    if ((chip == RT_NULL) || (chip->oob_size > FMINAND_MAX_OOB_SIZE))
    {
        return -RT_EINVAL;
    }

    err = fminand_read_oob_raw(chip, page, oob_buf);
    if (err != RT_EOK)
    {
        return err;
    }

    if ((data != RT_NULL) && (data_len > 0U))
    {
        rt_bool_t use_ecc = !fminand_is_buf_all_ff(oob_buf, chip->oob_size);

        rt_memcpy((void *)REG_NANDRA0, oob_buf, chip->oob_size);
        outpw(REG_NANDCMD, FMINAND_CMD_READ0);
        fminand_send_addr(0, (rt_int32_t)page, chip->row_addr_3byte);
        outpw(REG_NANDCMD, FMINAND_CMD_READSTART);

        err = fminand_wait_ready();
        if (err != RT_EOK)
        {
            return err;
        }

        err = fminand_dma_read(chip, data, data_len, use_ecc);
        if (err != RT_EOK)
        {
            return err;
        }

        rt_memcpy(oob_buf, (const void *)REG_NANDRA0, chip->oob_size);
    }

    if ((spare != RT_NULL) && (spare_len > 0U))
    {
        if (spare_len <= chip->oob_free)
        {
            rt_memcpy(spare, &oob_buf[FMINAND_OOB_RSVD_BYTES], spare_len);
        }
        else
        {
            rt_memcpy(spare, oob_buf, spare_len);
        }
    }

    return RT_EOK;
}

rt_err_t nu_fminand_hw_write_page(const struct nu_fminand_chip *chip,
                                  rt_uint32_t page,
                                  const rt_uint8_t *data,
                                  rt_uint32_t data_len,
                                  const rt_uint8_t *spare,
                                  rt_uint32_t spare_len)
{
    rt_uint8_t oob_buf[FMINAND_MAX_OOB_SIZE];
    rt_uint32_t non_ecc_len;
    rt_uint8_t status;
    rt_err_t err;

    if ((chip == RT_NULL) || (chip->oob_size > FMINAND_MAX_OOB_SIZE))
    {
        return -RT_EINVAL;
    }

    rt_memset(oob_buf, 0xFF, chip->oob_size);
    non_ecc_len = chip->oob_size - chip->ecc_bytes;

    if ((spare != RT_NULL) && (spare_len > 0U))
    {
        if (spare_len <= chip->oob_free)
        {
            rt_memcpy(&oob_buf[FMINAND_OOB_RSVD_BYTES], spare, spare_len);
        }
        else
        {
            rt_uint32_t copy_len = (spare_len < non_ecc_len) ? spare_len : non_ecc_len;
            rt_memcpy(oob_buf, spare, copy_len);
        }
    }

    if ((data == RT_NULL) || (data_len == 0U))
    {
        return fminand_write_oob_raw(chip, page, oob_buf, non_ecc_len);
    }

    rt_memset((void *)REG_NANDRA0, 0xFF, chip->oob_size);
    rt_memcpy((void *)REG_NANDRA0, oob_buf, non_ecc_len);

    fminand_select_cs0();
    outpw(REG_NANDCMD, FMINAND_CMD_SEQIN);
    fminand_send_addr(0, (rt_int32_t)page, chip->row_addr_3byte);

    err = fminand_dma_write(chip, data, data_len);
    if (err != RT_EOK)
    {
        return err;
    }

    outpw(REG_NANDCMD, FMINAND_CMD_PAGEPROG);
    err = fminand_wait_ready();
    if (err != RT_EOK)
    {
        return err;
    }

    status = fminand_read_status();
    if ((status & FMINAND_STATUS_FAIL) != 0U)
    {
        return -RT_EIO;
    }

    return RT_EOK;
}

rt_err_t nu_fminand_hw_write_page_raw(const struct nu_fminand_chip *chip,
                                      rt_uint32_t page,
                                      const rt_uint8_t *data,
                                      rt_uint32_t data_len)
{
    rt_uint8_t status;
    rt_err_t err;

    if ((chip == RT_NULL) || (data == RT_NULL) || (data_len == 0U) || (data_len > chip->page_size))
    {
        return -RT_EINVAL;
    }

    fminand_select_cs0();
    outpw(REG_NANDCMD, FMINAND_CMD_SEQIN);
    fminand_send_addr(0, (rt_int32_t)page, chip->row_addr_3byte);
    fminand_write_pio(data, data_len);
    outpw(REG_NANDCMD, FMINAND_CMD_PAGEPROG);

    err = fminand_wait_ready();
    if (err != RT_EOK)
    {
        return err;
    }

    status = fminand_read_status();
    return ((status & FMINAND_STATUS_FAIL) != 0U) ? -RT_EIO : RT_EOK;
}

rt_err_t nu_fminand_hw_erase_block(const struct nu_fminand_chip *chip, rt_uint32_t block)
{
    rt_uint32_t page;
    rt_uint8_t status;
    rt_err_t err;

    if ((chip == RT_NULL) || (block >= chip->total_blocks))
    {
        return -RT_EINVAL;
    }

    page = block * chip->pages_per_block;

    fminand_select_cs0();
    outpw(REG_NANDCMD, FMINAND_CMD_ERASE1);
    fminand_send_addr(-1, (rt_int32_t)page, chip->row_addr_3byte);
    outpw(REG_NANDCMD, FMINAND_CMD_ERASE2);

    err = fminand_wait_ready();
    if (err != RT_EOK)
    {
        return err;
    }

    status = fminand_read_status();
    if (((status & FMINAND_STATUS_FAIL) != 0U) || ((status & FMINAND_STATUS_WP) == 0U))
    {
        return -RT_EIO;
    }

    return RT_EOK;
}

rt_bool_t nu_fminand_hw_check_bad(const struct nu_fminand_chip *chip, rt_uint32_t block)
{
    rt_uint32_t base_page;
    rt_uint32_t idx;

    if ((chip == RT_NULL) || (block >= chip->total_blocks))
    {
        return RT_TRUE;
    }

    base_page = block * chip->pages_per_block;

    /* Check factory bad-block marker at OOB byte 0 of page 0 and page 1 */
    for (idx = 0U; idx < 2U; idx++)
    {
        fminand_select_cs0();
        outpw(REG_NANDCMD, FMINAND_CMD_READ0);
        fminand_send_addr((rt_int32_t)chip->page_size,
                          (rt_int32_t)(base_page + idx),
                          chip->row_addr_3byte);
        outpw(REG_NANDCMD, FMINAND_CMD_READSTART);

        if (fminand_wait_ready() != RT_EOK)
        {
            return RT_TRUE;
        }

        if (((rt_uint8_t)inpw(REG_NANDDATA)) != 0xFFU)
        {
            return RT_TRUE;
        }
    }

    return RT_FALSE;
}

rt_err_t nu_fminand_hw_mark_badblock(const struct nu_fminand_chip *chip, rt_uint32_t block)
{
    rt_uint8_t marker[2] = { 0x00U, 0x00U };
    rt_uint32_t page;

    if ((chip == RT_NULL) || (block >= chip->total_blocks))
    {
        return -RT_EINVAL;
    }

    /* Best-effort erase before writing non-0xFF factory bad-block marker */
    (void)nu_fminand_hw_erase_block(chip, block);

    page = block * chip->pages_per_block;
    return fminand_write_oob_raw(chip, page, marker, sizeof(marker));
}

#endif /* defined(BSP_USING_FMINAND) && defined(RT_USING_MTD_NAND) */
