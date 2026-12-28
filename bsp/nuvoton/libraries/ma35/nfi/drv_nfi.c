/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_NFI) && defined(RT_USING_MTD_NAND)

#include "NuMicro.h"
#include "board.h"
#include "drv_common.h"
#include "drv_sys.h"
#include "drv_nfi.h"
#include "rawnand.h"
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.nfi"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#define NFI_NANDCTL_PSIZE_2K    0x00010000UL
#define NFI_NANDCTL_PSIZE_4K    0x00020000UL
#define NFI_NANDCTL_PSIZE_8K    0x00030000UL

#define NFI_NANDCTL_BCH_T8      0x00100000UL
#define NFI_NANDCTL_BCH_T12     0x00200000UL
#define NFI_NANDCTL_BCH_T24     0x00040000UL

#define NFI_NANDCTL_CS_MSK      (NFI_NANDCTL_CS0_Msk | NFI_NANDCTL_CS1_Msk)
#define NFI_NANDCTL_CS0_ACT     NFI_NANDCTL_CS1_Msk
#define NFI_NANDCTL_CS_DESEL    (NFI_NANDCTL_CS0_Msk | NFI_NANDCTL_CS1_Msk)

#define NFI_NANDADDR_ENDADDR    0x80000000UL
#define NFI_DEFAULT_TIMING      0x00020305UL

#define BCH_PADDING_512         32U
#define BCH_PADDING_1024        64U
#define BCH_PARITY_T8           15U
#define BCH_PARITY_T12          23U
#define BCH_PARITY_T24          45U

#define NFI_TIMEOUT_LOOPS       500000U

/* Types / Structures ---------------------------------------------------------*/
struct nfi_bch_field_cfg
{
    rt_uint32_t field_len;
    rt_uint32_t padding_len;
    rt_uint32_t parity_len;
    rt_uint32_t total_fields;
};

/* Static Function Prototypes ------------------------------------------------*/
static void nfi_select_cs(struct nu_rawnand_bus *bus, rt_int32_t cs);
static rt_err_t nfi_wait_ready(struct nu_rawnand_bus *bus);
static void nfi_send_cmd(struct nu_rawnand_bus *bus, rt_uint8_t cmd);
static void nfi_send_addr(struct nu_rawnand_bus *bus,
                          rt_int32_t column,
                          rt_int32_t page,
                          rt_bool_t row_addr_3byte);
static void nfi_read_buf_pio(struct nu_rawnand_bus *bus, rt_uint8_t *buf, rt_uint32_t len);
static void nfi_write_buf_pio(struct nu_rawnand_bus *bus, const rt_uint8_t *buf, rt_uint32_t len);
static rt_err_t nfi_configure_bch(struct nu_rawnand_bus *bus, nu_rawnand_chip_t chip);
static rt_err_t nfi_read_page_hwecc(struct nu_rawnand_bus *bus,
                                    rt_uint32_t page,
                                    rt_uint8_t *data,
                                    rt_uint32_t data_len,
                                    rt_uint8_t *spare,
                                    rt_uint32_t spare_len);
static rt_err_t nfi_write_page_hwecc(struct nu_rawnand_bus *bus,
                                     rt_uint32_t page,
                                     const rt_uint8_t *data,
                                     rt_uint32_t data_len,
                                     const rt_uint8_t *spare,
                                     rt_uint32_t spare_len);

/* Static Variables ----------------------------------------------------------*/
rt_align(RT_ALIGN_SIZE) static rt_uint8_t s_nfi_dma_buf[RAWNAND_MAX_PAGE_SIZE];
static struct nu_rawnand_bus s_ma35_nfi_bus;

#if !defined(MTD_NFI_PARTITION_NUM)
#define MTD_NFI_PARTITION_NUM 3U
static struct rt_mtd_nand_device s_default_nfi_parts[MTD_NFI_PARTITION_NUM] =
{
    [0] = { .block_start = 0U,  .block_end = 63U,   .block_total = 64U   },
    [1] = { .block_start = 64U, .block_end = 1023U, .block_total = 960U  },
    [2] = { .block_start = 0U,  .block_end = 1023U, .block_total = 1024U }
};
#define MA35_NFI_PARTS s_default_nfi_parts
#else
#define MA35_NFI_PARTS mtd_partitions_nfi
#endif

static const rt_uint32_t s_bch_algo_reg[3] =
{
    NFI_NANDCTL_BCH_T8,
    NFI_NANDCTL_BCH_T12,
    NFI_NANDCTL_BCH_T24
};

static const rt_uint32_t s_bch_total_parity[3][3] =
{
    /* T8,   T12,  T24 */
    {  60U,  92U,  90U }, /* 2KB */
    { 120U, 184U, 180U }, /* 4KB */
    { 240U, 368U, 360U }  /* 8KB */
};

static const struct nu_rawnand_ops s_ma35_nfi_ops =
{
    .select_cs        = nfi_select_cs,
    .wait_ready       = nfi_wait_ready,
    .send_cmd         = nfi_send_cmd,
    .send_addr        = nfi_send_addr,
    .read_buf_pio     = nfi_read_buf_pio,
    .write_buf_pio    = nfi_write_buf_pio,
    .configure_bch    = nfi_configure_bch,
    .read_page_hwecc  = nfi_read_page_hwecc,
    .write_page_hwecc = nfi_write_page_hwecc
};

/* Functions Implementation --------------------------------------------------*/
static void nfi_ra_fill_ff(rt_uint32_t len)
{
    volatile rt_uint8_t *ra = (volatile rt_uint8_t *)&NFI->NANDRA[0];
    rt_uint32_t i;

    for (i = 0U; i < len; i++)
    {
        ra[i] = 0xFFU;
    }
}

static void nfi_ra_write(const rt_uint8_t *src, rt_uint32_t len)
{
    volatile rt_uint8_t *ra = (volatile rt_uint8_t *)&NFI->NANDRA[0];
    rt_uint32_t i;

    for (i = 0U; i < len; i++)
    {
        ra[i] = src[i];
    }
}

static void nfi_ra_read(rt_uint8_t *dst, rt_uint32_t len)
{
    volatile const rt_uint8_t *ra = (volatile const rt_uint8_t *)&NFI->NANDRA[0];
    rt_uint32_t i;

    for (i = 0U; i < len; i++)
    {
        dst[i] = ra[i];
    }
}

static void nfi_select_cs(struct nu_rawnand_bus *bus, rt_int32_t cs)
{
    RT_UNUSED(bus);

    if (cs == 0)
    {
        NFI->NANDCTL = (NFI->NANDCTL & ~NFI_NANDCTL_CS_MSK) | NFI_NANDCTL_CS0_ACT;
    }
    else
    {
        NFI->NANDCTL |= NFI_NANDCTL_CS_DESEL;
    }
}

static rt_err_t nfi_wait_ready(struct nu_rawnand_bus *bus)
{
    rt_uint32_t loops = NFI_TIMEOUT_LOOPS;

    RT_UNUSED(bus);

    /*
     * Flush posted APB command/address write and wait >= ONFI tWB (100 ns max)
     * before sampling R/B0#, avoiding early ready false-positives at 800 MHz.
     */
    (void)NFI->NANDINTSTS;
#if defined(__aarch64__) || defined(__ARM_ARCH)
    __asm__ volatile("dsb sy" ::: "memory");
#endif
    rt_hw_us_delay(1);

    while ((NFI->NANDINTSTS & NFI_NANDINTSTS_RB0Status_Msk) == 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
        rt_hw_us_delay(1);
    }

    return RT_EOK;
}

static void nfi_send_cmd(struct nu_rawnand_bus *bus, rt_uint8_t cmd)
{
    RT_UNUSED(bus);
    NFI->NANDCMD = cmd;
}

static void nfi_send_addr(struct nu_rawnand_bus *bus,
                          rt_int32_t column,
                          rt_int32_t page,
                          rt_bool_t row_addr_3byte)
{
    RT_UNUSED(bus);

    if ((column >= 0) && (page < 0) && (column < 0x100))
    {
        NFI->NANDADDR = ((rt_uint32_t)column & 0xFFU) | NFI_NANDADDR_ENDADDR;
        return;
    }

    if (column >= 0)
    {
        NFI->NANDADDR = (rt_uint32_t)column & 0xFFU;
        if (page >= 0)
        {
            NFI->NANDADDR = ((rt_uint32_t)column >> 8) & 0xFFU;
        }
        else
        {
            NFI->NANDADDR = (((rt_uint32_t)column >> 8) & 0xFFU) | NFI_NANDADDR_ENDADDR;
        }
    }

    if (page >= 0)
    {
        NFI->NANDADDR = (rt_uint32_t)page & 0xFFU;
        if (row_addr_3byte)
        {
            NFI->NANDADDR = ((rt_uint32_t)page >> 8) & 0xFFU;
            NFI->NANDADDR = (((rt_uint32_t)page >> 16) & 0xFFU) | NFI_NANDADDR_ENDADDR;
        }
        else
        {
            NFI->NANDADDR = (((rt_uint32_t)page >> 8) & 0xFFU) | NFI_NANDADDR_ENDADDR;
        }
    }
}

static void nfi_read_buf_pio(struct nu_rawnand_bus *bus, rt_uint8_t *buf, rt_uint32_t len)
{
    rt_uint32_t i;

    RT_UNUSED(bus);

    for (i = 0U; i < len; i++)
    {
        buf[i] = (rt_uint8_t)NFI->NANDDATA;
    }
}

static void nfi_write_buf_pio(struct nu_rawnand_bus *bus, const rt_uint8_t *buf, rt_uint32_t len)
{
    rt_uint32_t i;

    RT_UNUSED(bus);

    for (i = 0U; i < len; i++)
    {
        NFI->NANDDATA = buf[i];
    }
}

static rt_int32_t nfi_get_page_size_idx(rt_uint32_t page_size)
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

static void nfi_apply_pwron_overrides(nu_rawnand_chip_t chip)
{
    rt_uint32_t pwron;
    rt_uint32_t phys_oob = chip->oob_size;
    rt_int32_t psize_idx;

    /*
     * MA35 xusb.bin unconditionally applies PWRONOTP / PWRONPIN[7:6] ECC
     * selection regardless of boot source.  Mirror that rule while guarding
     * against OOB sizes smaller than the requested BCH parity.
     */
    pwron = SYS->PWRONOTP;
    if ((pwron & 0x1UL) == 0U)
    {
        pwron = (pwron & ~0xFD00UL) | (SYS->PWRONPIN << 8);
    }

    if ((nu_get_bootfrom_source() == evBootFrom_RAW_NAND) &&
        ((pwron & 0x00003000UL) != 0U))
    {
        rt_uint32_t page_sz = 1024U << ((pwron >> 12) & 0x3U);
        switch (page_sz)
        {
        case 2048U:
            chip->page_size       = 2048U;
            chip->pages_per_block = 64U;
            chip->bch_algo        = 0;
            break;
        case 4096U:
            chip->page_size       = 4096U;
            chip->pages_per_block = 128U;
            chip->bch_algo        = 0;
            break;
        case 8192U:
            chip->page_size       = 8192U;
            chip->pages_per_block = 128U;
            chip->bch_algo        = 1;
            break;
        default:
            break;
        }
    }

    psize_idx = nfi_get_page_size_idx(chip->page_size);
    if (psize_idx < 0)
    {
        return;
    }

    if ((pwron & 0x0000C000UL) != 0U)
    {
        switch (pwron & 0x0000C000UL)
        {
        case 0x4000UL:
            if (phys_oob >= (8U + s_bch_total_parity[psize_idx][1]))
            {
                chip->bch_algo = 1; /* T12 */
                chip->oob_size = 8U + s_bch_total_parity[psize_idx][1];
            }
            break;
        case 0x8000UL:
            if (phys_oob >= (8U + s_bch_total_parity[psize_idx][2]))
            {
                chip->bch_algo = 2; /* T24 */
                chip->oob_size = 8U + s_bch_total_parity[psize_idx][2];
            }
            break;
        case 0xC000UL:
            if (phys_oob >= 8U)
            {
                chip->bch_algo = -1; /* NoECC */
                chip->oob_size = 8U;
            }
            break;
        default:
            break;
        }
    }
}

static rt_err_t nfi_configure_bch(struct nu_rawnand_bus *bus, nu_rawnand_chip_t chip)
{
    rt_int32_t psize_idx;
    rt_uint32_t psize_reg;
    rt_uint32_t ctl;

    RT_UNUSED(bus);

    psize_idx = nfi_get_page_size_idx(chip->page_size);
    if (psize_idx < 0)
    {
        LOG_E("Unsupported NAND page size: %u", chip->page_size);
        return -RT_EINVAL;
    }

    if (psize_idx == 0)
    {
        chip->bch_algo = 0; /* 2KB -> T8 (60B) */
    }
    else if (psize_idx == 1)
    {
        chip->bch_algo = (chip->oob_size < 188U) ? 0 : 1; /* 4KB -> T12 (184B) or T8 (120B) */
    }
    else
    {
        chip->bch_algo = (chip->oob_size < 364U) ? 0 : 2; /* 8KB -> T24 (360B) or T8 (240B) */
    }

    nfi_apply_pwron_overrides(chip);

    psize_idx = nfi_get_page_size_idx(chip->page_size);
    if (psize_idx < 0)
    {
        return -RT_EINVAL;
    }

    if (chip->bch_algo >= 0)
    {
        chip->ecc_bytes = s_bch_total_parity[psize_idx][chip->bch_algo];
    }
    else
    {
        chip->ecc_bytes = 0U;
    }

    if (chip->oob_size < (chip->ecc_bytes + RAWNAND_OOB_RSVD_BYTES))
    {
        LOG_E("OOB size %u too small for ECC (%u bytes)", chip->oob_size, chip->ecc_bytes);
        return -RT_EINVAL;
    }

    chip->oob_free = chip->oob_size - chip->ecc_bytes - RAWNAND_OOB_RSVD_BYTES;
    psize_reg      = (rt_uint32_t)(psize_idx + 1) << NFI_NANDCTL_PSIZE_Pos;

    ctl = NFI->NANDCTL & ~(NFI_NANDCTL_PSIZE_Msk | NFI_NANDCTL_BCHTSEL_Msk);
    if (chip->bch_algo >= 0)
    {
        ctl |= s_bch_algo_reg[chip->bch_algo] | psize_reg |
               NFI_NANDCTL_PROT3BEN_Msk | NFI_NANDCTL_REDUNAUTOWEN_Msk |
               NFI_NANDCTL_ECCEN_Msk | NFI_NANDCTL_ECCCHK_Msk;
    }
    else
    {
        ctl &= ~(NFI_NANDCTL_PROT3BEN_Msk | NFI_NANDCTL_REDUNAUTOWEN_Msk |
                 NFI_NANDCTL_ECCEN_Msk | NFI_NANDCTL_ECCCHK_Msk);
        ctl |= psize_reg;
    }
    NFI->NANDCTL   = ctl;
    NFI->NANDRACTL = chip->oob_size;

    return RT_EOK;
}

static rt_err_t nfi_get_bch_field_cfg(struct nfi_bch_field_cfg *cfg)
{
    rt_uint32_t ctl = NFI->NANDCTL;
    rt_uint32_t page_bytes;

    switch (ctl & NFI_NANDCTL_BCHTSEL_Msk)
    {
    case NFI_NANDCTL_BCH_T24:
        cfg->field_len   = 1024U;
        cfg->padding_len = BCH_PADDING_1024;
        cfg->parity_len  = BCH_PARITY_T24;
        break;
    case NFI_NANDCTL_BCH_T12:
        cfg->field_len   = 512U;
        cfg->padding_len = BCH_PADDING_512;
        cfg->parity_len  = BCH_PARITY_T12;
        break;
    case NFI_NANDCTL_BCH_T8:
        cfg->field_len   = 512U;
        cfg->padding_len = BCH_PADDING_512;
        cfg->parity_len  = BCH_PARITY_T8;
        break;
    default:
        return -RT_EINVAL;
    }

    switch (ctl & NFI_NANDCTL_PSIZE_Msk)
    {
    case NFI_NANDCTL_PSIZE_8K:
        page_bytes = 8192U;
        break;
    case NFI_NANDCTL_PSIZE_4K:
        page_bytes = 4096U;
        break;
    case NFI_NANDCTL_PSIZE_2K:
        page_bytes = 2048U;
        break;
    default:
        return -RT_EINVAL;
    }

    cfg->total_fields = page_bytes / cfg->field_len;
    return RT_EOK;
}

static void nfi_apply_single_err(const struct nfi_bch_field_cfg *cfg,
                                 rt_uint32_t field_idx,
                                 rt_uint32_t err_addr,
                                 rt_uint8_t err_mask,
                                 rt_uint8_t *field_buf)
{
    volatile rt_uint8_t *smra = (volatile rt_uint8_t *)&NFI->NANDRA[0];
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

    smra_ofs    = err_addr - (cfg->field_len + cfg->padding_len - cfg->parity_len);
    parity_base = (NFI->NANDRACTL & 0x1FFU) - (cfg->parity_len * cfg->total_fields);
    smra[parity_base + (cfg->parity_len * (field_idx - 1U)) + smra_ofs] ^= err_mask;
}

static void nfi_correct_field(rt_uint32_t field_idx, rt_uint32_t err_cnt, rt_uint8_t *page_buf)
{
    struct nfi_bch_field_cfg cfg;
    rt_uint8_t err_data[24];
    rt_uint32_t err_addr[24];
    rt_uint32_t reg_cnt;
    rt_uint32_t i;
    rt_uint8_t *field_buf;

    if (nfi_get_bch_field_cfg(&cfg) != RT_EOK)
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
        rt_uint32_t val = NFI->NANDECCED[i];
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
        rt_uint32_t val = NFI->NANDECCEA[i];
        err_addr[i * 2U + 0U] = val & 0x07FFU;
        err_addr[i * 2U + 1U] = (val >> 16) & 0x07FFU;
    }

    field_buf = page_buf + ((field_idx - 1U) * cfg.field_len);
#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, field_buf, (int)cfg.field_len);
#endif

    for (i = 0U; i < err_cnt; i++)
    {
        nfi_apply_single_err(&cfg, field_idx, err_addr[i], err_data[i], field_buf);
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, field_buf, (int)cfg.field_len);
#endif
}

static rt_int32_t nfi_parse_ecc_group(rt_uint32_t group_idx,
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
            nfi_correct_field((group_idx * 4U) + sub_idx, cnt, dma_buf);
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

static rt_int32_t nfi_poll_bch_status(rt_uint32_t page_size, rt_uint8_t *dma_buf)
{
    rt_uint32_t field_groups;
    rt_uint32_t group_idx;
    rt_int32_t corrected = 0;

    if ((NFI->NANDINTSTS & NFI_NANDINTSTS_ECCFLDIF_Msk) == 0U)
    {
        return 0;
    }

    field_groups = ((NFI->NANDCTL & NFI_NANDCTL_BCHTSEL_Msk) == NFI_NANDCTL_BCH_T24) ?
                   (page_size / 1024U) : (page_size / 512U);
    field_groups = (field_groups < 4U) ? 1U : (field_groups / 4U);

    for (group_idx = 0U; group_idx < field_groups; group_idx++)
    {
        rt_uint32_t status = NFI->NANDECCES[group_idx];
        rt_int32_t grp_ret;

        if (status == 0U)
        {
            continue;
        }

        grp_ret = nfi_parse_ecc_group(group_idx, status, dma_buf);
        if (grp_ret < 0)
        {
            return -1;
        }
        corrected += grp_ret;
    }

    return corrected;
}

static rt_err_t nfi_prepare_dmac(const struct nu_rawnand_chip *chip, rt_bool_t enable_ecc)
{
    rt_uint32_t loops = NFI_TIMEOUT_LOOPS;

    while ((NFI->DMACTL & NFI_DMACTL_DMABUSY_Msk) != 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
    }

    NFI->DMACTL |= (NFI_DMACTL_DMACEN_Msk | NFI_DMACTL_DMARST_Msk);
    loops = NFI_TIMEOUT_LOOPS;
    while ((NFI->DMACTL & NFI_DMACTL_DMARST_Msk) != 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
    }

    NFI->NANDINTSTS = (NFI_NANDINTSTS_DMAIF_Msk | NFI_NANDINTSTS_ECCFLDIF_Msk | NFI_NANDINTSTS_RB0IF_Msk);
    NFI->NANDINTEN &= ~(NFI_NANDINTEN_DMAIE_Msk | NFI_NANDINTEN_ECCFLDIE_Msk);
    NFI->DMASA      = (rt_uint32_t)VA2PA(s_nfi_dma_buf);
    NFI->DMAINTEN   = NFI_DMAINTEN_ABORTIEN_Msk;
    NFI->NANDRACTL  = chip->oob_size;

    if (enable_ecc && (chip->bch_algo >= 0))
    {
        NFI->NANDCTL = (NFI->NANDCTL & ~NFI_NANDCTL_BCHTSEL_Msk) | s_bch_algo_reg[chip->bch_algo];
        NFI->NANDCTL |= (NFI_NANDCTL_PROT3BEN_Msk | NFI_NANDCTL_REDUNAUTOWEN_Msk |
                         NFI_NANDCTL_ECCEN_Msk | NFI_NANDCTL_ECCCHK_Msk);
    }
    else
    {
        NFI->NANDCTL &= ~(NFI_NANDCTL_PROT3BEN_Msk | NFI_NANDCTL_REDUNAUTOWEN_Msk |
                          NFI_NANDCTL_ECCEN_Msk | NFI_NANDCTL_ECCCHK_Msk);
    }

    nfi_select_cs(RT_NULL, 0);
    return RT_EOK;
}

static void nfi_abort_dmac(void)
{
    rt_uint32_t loops = NFI_TIMEOUT_LOOPS;

    NFI->NANDINTSTS = (NFI_NANDINTSTS_ECCFLDIF_Msk | NFI_NANDINTSTS_DMAIF_Msk);
    NFI->DMACTL     = (NFI_DMACTL_DMACEN_Msk | NFI_DMACTL_DMARST_Msk);
    NFI->NANDCTL   |= NFI_NANDCTL_SWRST_Msk;

    while ((NFI->NANDCTL & NFI_NANDCTL_SWRST_Msk) != 0U)
    {
        if (--loops == 0U)
        {
            break;
        }
    }
}

static rt_err_t nfi_wait_dma_read_ecc(rt_uint32_t page_size, rt_int32_t *total_corrected)
{
    rt_uint32_t loops = NFI_TIMEOUT_LOOPS;
    rt_int32_t corrected = 0;

    do
    {
        if ((NFI->NANDINTSTS & NFI_NANDINTSTS_ECCFLDIF_Msk) != 0U)
        {
            rt_int32_t stat = nfi_poll_bch_status(page_size, s_nfi_dma_buf);
            if (stat < 0)
            {
                nfi_abort_dmac();
                return -RT_EIO;
            }
            corrected += stat;
            NFI->NANDINTSTS = NFI_NANDINTSTS_ECCFLDIF_Msk;
        }
        if (--loops == 0U)
        {
            nfi_abort_dmac();
            return -RT_ETIMEOUT;
        }
    }
    while (((NFI->NANDINTSTS & NFI_NANDINTSTS_DMAIF_Msk) == 0U) ||
           ((NFI->NANDINTSTS & NFI_NANDINTSTS_ECCFLDIF_Msk) != 0U));

    if (total_corrected != RT_NULL)
    {
        *total_corrected = corrected;
    }
    return RT_EOK;
}

static rt_err_t nfi_wait_dma_done(void)
{
    rt_uint32_t loops = NFI_TIMEOUT_LOOPS;

    while ((NFI->NANDINTSTS & NFI_NANDINTSTS_DMAIF_Msk) == 0U)
    {
        if (--loops == 0U)
        {
            nfi_abort_dmac();
            return -RT_ETIMEOUT;
        }
    }

    return RT_EOK;
}

static rt_err_t nfi_dma_read(const struct nu_rawnand_chip *chip,
                             rt_uint8_t *dst,
                             rt_uint32_t copy_len,
                             rt_bool_t enable_ecc)
{
    rt_int32_t corrected = 0;
    rt_err_t err;

    err = nfi_prepare_dmac(chip, enable_ecc);
    if (err != RT_EOK)
    {
        return err;
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, s_nfi_dma_buf, (int)chip->page_size);
#endif

    NFI->NANDCTL |= NFI_NANDCTL_DRDEN_Msk;

    err = (enable_ecc && (chip->bch_algo >= 0)) ?
          nfi_wait_dma_read_ecc(chip->page_size, &corrected) : nfi_wait_dma_done();
    if (err != RT_EOK)
    {
        return err;
    }

    NFI->NANDINTSTS = NFI_NANDINTSTS_DMAIF_Msk;

#if defined(RT_USING_CACHE)
    if (corrected > 0)
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, s_nfi_dma_buf, (int)chip->page_size);
    }
    else
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, s_nfi_dma_buf, (int)chip->page_size);
    }
#endif

    if ((dst != RT_NULL) && (copy_len > 0U))
    {
        rt_memcpy(dst, s_nfi_dma_buf, copy_len);
    }

    return RT_EOK;
}

static rt_err_t nfi_dma_write(const struct nu_rawnand_chip *chip,
                              const rt_uint8_t *src,
                              rt_uint32_t src_len)
{
    rt_uint32_t ra0;
    rt_err_t err;

    err = nfi_prepare_dmac(chip, RT_TRUE);
    if (err != RT_EOK)
    {
        return err;
    }

    if (src_len < chip->page_size)
    {
        rt_memset(s_nfi_dma_buf, 0xFF, chip->page_size);
    }
    if ((src != RT_NULL) && (src_len > 0U))
    {
        rt_memcpy(s_nfi_dma_buf, src, src_len);
    }

#if defined(RT_USING_CACHE)
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, s_nfi_dma_buf, (int)chip->page_size);
#endif

    if (chip->bch_algo >= 0)
    {
        ra0 = NFI->NANDRA[0];
        if ((ra0 & 0xFF000000UL) == 0xFF000000UL)
        {
            ra0 &= ~0xFF000000UL;
        }
        if ((ra0 & 0x00FF0000UL) == 0x00FF0000UL)
        {
            ra0 &= ~0x00FF0000UL;
        }
        NFI->NANDRA[0] = ra0;
    }

    NFI->NANDCTL |= NFI_NANDCTL_DWREN_Msk;
    err = nfi_wait_dma_done();
    if (err != RT_EOK)
    {
        return err;
    }

    NFI->NANDINTSTS = NFI_NANDINTSTS_DMAIF_Msk;
    return RT_EOK;
}

static rt_uint32_t nfi_count_zero_bits(const rt_uint8_t *buf, rt_uint32_t len, rt_uint32_t limit)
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

static rt_err_t nfi_read_page_hwecc(struct nu_rawnand_bus *bus,
                                    rt_uint32_t page,
                                    rt_uint8_t *data,
                                    rt_uint32_t data_len,
                                    rt_uint8_t *spare,
                                    rt_uint32_t spare_len)
{
    const struct nu_rawnand_chip *chip = &bus->chip;
    rt_uint8_t oob_buf[RAWNAND_MAX_OOB_SIZE];
    rt_bool_t need_oob;
    rt_err_t err;

    if (chip->oob_size > RAWNAND_MAX_OOB_SIZE)
    {
        return -RT_EINVAL;
    }

    need_oob = (chip->bch_algo >= 0) || ((spare != RT_NULL) && (spare_len > 0U));
    if (need_oob)
    {
        err = nu_rawnand_read_oob_raw(bus, page, oob_buf, chip->oob_size);
        if (err != RT_EOK)
        {
            return err;
        }
    }
    else
    {
        rt_memset(oob_buf, 0xFF, chip->oob_size);
    }

    if ((data != RT_NULL) && (data_len > 0U))
    {
        rt_bool_t use_ecc = (chip->bch_algo >= 0) &&
                            !nu_rawnand_is_buf_all_ff(oob_buf, chip->oob_size);

        if (chip->bch_algo >= 0)
        {
            nfi_ra_write(oob_buf, chip->oob_size);
        }
        nfi_send_cmd(bus, RAWNAND_CMD_READ0);
        nfi_send_addr(bus, 0, (rt_int32_t)page, chip->row_addr_3byte);
        nfi_send_cmd(bus, RAWNAND_CMD_READSTART);

        err = nfi_wait_ready(bus);
        if (err != RT_EOK)
        {
            return err;
        }

        err = nfi_dma_read(chip, data, data_len, use_ecc);
        if (err != RT_EOK)
        {
            /*
             * Every page programmed by nfi_dma_write() with BCH enabled clears
             * OOB bytes 2..3 to 0x00.  If an erased page had minor bitflip(s)
             * in OOB that triggered BCH check failure, re-read raw and verify
             * total zero bits are within BCH threshold; if so, scrub as 0xFF.
             */
            if (use_ecc && (err == -RT_EIO) &&
                (oob_buf[2] == 0xFFU) && (oob_buf[3] == 0xFFU))
            {
                rt_uint32_t max_flips = 8U * (chip->page_size / 512U);
                rt_uint32_t flips = nfi_count_zero_bits(oob_buf, chip->oob_size, max_flips);

                if (flips <= max_flips)
                {
                    nfi_send_cmd(bus, RAWNAND_CMD_READ0);
                    nfi_send_addr(bus, 0, (rt_int32_t)page, chip->row_addr_3byte);
                    nfi_send_cmd(bus, RAWNAND_CMD_READSTART);
                    if ((nfi_wait_ready(bus) == RT_EOK) &&
                        (nfi_dma_read(chip, data, data_len, RT_FALSE) == RT_EOK))
                    {
                        flips += nfi_count_zero_bits(s_nfi_dma_buf, chip->page_size, max_flips);
                        if (flips <= max_flips)
                        {
                            rt_memset(data, 0xFF, data_len);
                            rt_memset(oob_buf, 0xFF, chip->oob_size);
                            err = RT_EOK;
                        }
                    }
                }
            }
            if (err != RT_EOK)
            {
                return err;
            }
        }
        else if (use_ecc)
        {
            nfi_ra_read(oob_buf, chip->oob_size);
        }
    }

    if ((spare != RT_NULL) && (spare_len > 0U))
    {
        if (spare_len <= chip->oob_free)
        {
            rt_memcpy(spare, &oob_buf[RAWNAND_OOB_RSVD_BYTES], spare_len);
        }
        else
        {
            rt_memcpy(spare, oob_buf, spare_len);
        }
    }

    return RT_EOK;
}

static rt_err_t nfi_write_page_hwecc(struct nu_rawnand_bus *bus,
                                     rt_uint32_t page,
                                     const rt_uint8_t *data,
                                     rt_uint32_t data_len,
                                     const rt_uint8_t *spare,
                                     rt_uint32_t spare_len)
{
    const struct nu_rawnand_chip *chip = &bus->chip;
    rt_uint8_t oob_buf[RAWNAND_MAX_OOB_SIZE];
    rt_uint32_t non_ecc_len;
    rt_uint8_t status = 0U;
    rt_err_t err;

    if (chip->oob_size > RAWNAND_MAX_OOB_SIZE)
    {
        return -RT_EINVAL;
    }

    rt_memset(oob_buf, 0xFF, chip->oob_size);
    non_ecc_len = chip->oob_size - chip->ecc_bytes;

    if ((spare != RT_NULL) && (spare_len > 0U))
    {
        if (spare_len <= chip->oob_free)
        {
            rt_memcpy(&oob_buf[RAWNAND_OOB_RSVD_BYTES], spare, spare_len);
        }
        else
        {
            rt_uint32_t copy_len = (spare_len < non_ecc_len) ? spare_len : non_ecc_len;
            rt_memcpy(oob_buf, spare, copy_len);
        }
    }

    if ((data == RT_NULL) || (data_len == 0U))
    {
        return nu_rawnand_write_oob_raw(bus, page, oob_buf, non_ecc_len);
    }

    if (chip->bch_algo >= 0)
    {
        nfi_ra_fill_ff(chip->oob_size);
        nfi_ra_write(oob_buf, non_ecc_len);
    }

    nfi_select_cs(bus, 0);
    nfi_send_cmd(bus, RAWNAND_CMD_SEQIN);
    nfi_send_addr(bus, 0, (rt_int32_t)page, chip->row_addr_3byte);

    err = nfi_dma_write(chip, data, data_len);
    if (err != RT_EOK)
    {
        return err;
    }

    if ((chip->bch_algo < 0) && (spare != RT_NULL) && (spare_len > 0U))
    {
        nfi_write_buf_pio(bus, oob_buf, non_ecc_len);
    }

    nfi_send_cmd(bus, RAWNAND_CMD_PAGEPROG);
    err = nfi_wait_ready(bus);
    if (err != RT_EOK)
    {
        return err;
    }

    nfi_send_cmd(bus, RAWNAND_CMD_STATUS);
    nfi_read_buf_pio(bus, &status, 1U);
    return ((status & RAWNAND_STATUS_FAIL) != 0U) ? -RT_EIO : RT_EOK;
}

int rt_hw_mtd_nfi_init(void)
{
    rt_uint32_t loops = NFI_TIMEOUT_LOOPS;

    CLK_EnableModuleClock(NAND_MODULE);
    SYS_ResetModule(NAND_RST);

    NFI->GCTL      = NFI_GCTL_NANDEN_Msk;
    NFI->NANDTMCTL = NFI_DEFAULT_TIMING;
    nfi_select_cs(RT_NULL, 0);
    NFI->NANDECTL  = NFI_NANDECTL_WP_Msk;

    NFI->NANDCTL |= NFI_NANDCTL_SWRST_Msk;
    while ((NFI->NANDCTL & NFI_NANDCTL_SWRST_Msk) != 0U)
    {
        if (--loops == 0U)
        {
            return -RT_ETIMEOUT;
        }
    }

    s_ma35_nfi_bus.ops = &s_ma35_nfi_ops;
    return (int)nu_rawnand_mtd_register(&s_ma35_nfi_bus,
                                        MA35_NFI_PARTS,
                                        MTD_NFI_PARTITION_NUM,
                                        "rawnd");
}
INIT_DEVICE_EXPORT(rt_hw_mtd_nfi_init);

#endif /* defined(BSP_USING_NFI) && defined(RT_USING_MTD_NAND) */
