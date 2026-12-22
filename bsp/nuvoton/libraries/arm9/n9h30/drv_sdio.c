/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(BSP_USING_SDH) && defined(RT_USING_SDIO) && \
    (defined(BSP_USING_EMMC) || defined(BSP_USING_SDH0) || defined(BSP_USING_SDH1))

#include "drv_sys.h"
#if defined(RT_USING_DFS)
#include <dfs_fs.h>
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.sdio"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#if defined(RT_USING_CACHE)
#define SDH_ALIGN_LEN 32U
#else
#define SDH_ALIGN_LEN 4U
#endif

#if !defined(SDH_BLOCK_SIZE)
#define SDH_BLOCK_SIZE 512UL
#endif

#define SDH_BUFF_SIZE       (SDH_BLOCK_SIZE * 8UL)
#define NU_SDH_POLL_TIMEOUT 0x100000UL
#define NU_SDH_DMA_PHYS(p)  ((rt_uint32_t)(rt_ubase_t)(p) & ~NONCACHEABLE)

#if defined(BSP_USING_SDH0) && defined(BSP_USING_SDH1)
#define NU_SDH1_SHARED 1
#endif

/* Types / Structures ---------------------------------------------------------*/
enum
{
    SDH_START = -1,
#if defined(BSP_USING_EMMC)
    SDH_EMMC_IDX,
#endif
#if defined(BSP_USING_SDH0)
    SDH0_IDX,
#endif
#if defined(BSP_USING_SDH1)
    SDH1_IDX,
#endif
    SDH_CNT
};

struct nu_sdh
{
    struct rt_mmcsd_host *host;
    const char *name;
    const char *mnt_point;
    SDH_T *base;
    rt_uint32_t port;
    IRQn_Type irqn;
    E_SYS_IPRST rstidx;
    E_SYS_IPCLK clkidx;
    rt_bool_t is_emmc;
    rt_bool_t mounted;

    rt_uint8_t *cachebuf;
    rt_uint32_t u32CmdResp0;
    rt_uint32_t u32CmdResp1;
    rt_uint32_t u32CurClk;
    rt_tick_t LastNotice;
};
typedef struct nu_sdh *nu_sdh_t;

/* Static Function Prototypes ------------------------------------------------*/
extern void SDH_Set_clock(SDH_T *sdh, uint32_t sd_clock_khz);
static void nu_sdh_select_port(nu_sdh_t NuSdh);
static int SDH_SetBusWidth(nu_sdh_t NuSdh, rt_uint32_t bw);
static int SDH_GetBusStatus(nu_sdh_t NuSdh, rt_uint32_t mask);
static int SDH_GetCD(nu_sdh_t NuSdh);
static void SDH_Enable(nu_sdh_t NuSdh);
static void nu_sdh_isr(int vector, void *param);

/* Static Variables ----------------------------------------------------------*/
#if defined(BSP_USING_EMMC)
rt_align(SDH_ALIGN_LEN) static rt_uint32_t g_au32CacheBuf_EMMC[SDH_BUFF_SIZE / 4U];
#endif
#if defined(BSP_USING_SDH0)
rt_align(SDH_ALIGN_LEN) static rt_uint32_t g_au32CacheBuf_SDH0[SDH_BUFF_SIZE / 4U];
#endif
#if defined(BSP_USING_SDH1)
rt_align(SDH_ALIGN_LEN) static rt_uint32_t g_au32CacheBuf_SDH1[SDH_BUFF_SIZE / 4U];
#endif

#if defined(NU_SDH1_SHARED)
static struct rt_mutex s_sdh1_lock;
#endif

static struct nu_sdh nu_sdh_arr[] = {
#if defined(BSP_USING_EMMC)
    {
        .name = "emmc",
        .mnt_point = "/emmc",
        .base = SDH0,
        .port = SD_PORT0,
        .irqn = IRQ_FMI,
        .rstidx = FMIRST,
        .clkidx = EMMCCKEN,
        .is_emmc = RT_TRUE,
        .cachebuf = (rt_uint8_t *)g_au32CacheBuf_EMMC,
    },
#endif
#if defined(BSP_USING_SDH0)
    {
        .name = "sdh0",
        .mnt_point = "/sd0",
        .base = SDH1,
        .port = SD_PORT0,
        .irqn = IRQ_SDH,
        .rstidx = SDIORST,
        .clkidx = SDHCKEN,
        .is_emmc = RT_FALSE,
        .cachebuf = (rt_uint8_t *)g_au32CacheBuf_SDH0,
    },
#endif
#if defined(BSP_USING_SDH1)
    {
        .name = "sdh1",
        .mnt_point = "/sd1",
        .base = SDH1,
        .port = SD_PORT1,
        .irqn = IRQ_SDH,
        .rstidx = SDIORST,
        .clkidx = SDHCKEN,
        .is_emmc = RT_FALSE,
        .cachebuf = (rt_uint8_t *)g_au32CacheBuf_SDH1,
    },
#endif
};

/* Functions Implementation --------------------------------------------------*/
static rt_uint32_t nu_sdh_port_ctl_bits(nu_sdh_t NuSdh)
{
    return (NuSdh->port == SD_PORT1) ? (1UL << SDH_CTL_SDPORT_Pos) : 0UL;
}

static rt_uint32_t nu_sdh_clkkeep_msk(nu_sdh_t NuSdh)
{
    return (NuSdh->port == SD_PORT1) ? SDH_CTL_CLKKEEP1_Msk : SDH_CTL_CLKKEEP0_Msk;
}

static void nu_sdh_lock(nu_sdh_t NuSdh)
{
#if defined(NU_SDH1_SHARED)
    if (NuSdh->base == SDH1)
    {
        rt_mutex_take(&s_sdh1_lock, RT_WAITING_FOREVER);
    }
#else
    RT_UNUSED(NuSdh);
#endif
}

static void nu_sdh_unlock(nu_sdh_t NuSdh)
{
#if defined(NU_SDH1_SHARED)
    if (NuSdh->base == SDH1)
    {
        rt_mutex_release(&s_sdh1_lock);
    }
#else
    RT_UNUSED(NuSdh);
#endif
}

static void nu_sdh_select_port(nu_sdh_t NuSdh)
{
    SDH_T *sdh = NuSdh->base;

    if (sdh == SDH1)
    {
        sdh->CTL = (sdh->CTL & ~SDH_CTL_SDPORT_Msk) | nu_sdh_port_ctl_bits(NuSdh);
    }
}

static int SDH_SetBusWidth(nu_sdh_t NuSdh, rt_uint32_t bw)
{
    SDH_T *sdh = NuSdh->base;

    nu_sdh_select_port(NuSdh);
    if (bw == 4U)
    {
        sdh->CTL |= SDH_CTL_DBW_Msk;
        return 0;
    }
    if (bw == 1U)
    {
        sdh->CTL &= ~SDH_CTL_DBW_Msk;
        return 0;
    }

    return -1;
}

static int SDH_GetBusStatus(nu_sdh_t NuSdh, rt_uint32_t mask)
{
    SDH_T *sdh = NuSdh->base;
    int cnt = 0x100000;
    rt_uint32_t check_mask = (mask != 0U) ? mask : SDH_INTSTS_DAT0STS_Msk;

    nu_sdh_select_port(NuSdh);
    while (cnt-- > 0)
    {
        int clk_tout = 0x10000;

        sdh->CTL |= SDH_CTL_CLK8OEN_Msk;
        while (((sdh->CTL & SDH_CTL_CLK8OEN_Msk) != 0U) && (clk_tout-- > 0))
        {
        }
        if (clk_tout < 0)
        {
            return -RT_ETIMEOUT;
        }

        if (SDH_GET_INT_FLAG(sdh, check_mask))
        {
            return RT_EOK;
        }
    }

    return -RT_ETIMEOUT;
}

static int SDH_GetCD(nu_sdh_t NuSdh)
{
    SDH_T *sdh = NuSdh->base;
    rt_uint32_t cdsrc_msk;
    rt_uint32_t cdsts_msk;
    rt_uint32_t clkkeep_msk;
    int i32CD = 0;

    if (NuSdh->is_emmc)
    {
        return 1;
    }

    if ((sdh->GCTL & SDH_GCTL_SDEN_Msk) != SDH_GCTL_SDEN_Msk)
    {
        return 0;
    }

    cdsrc_msk = (NuSdh->port == SD_PORT1) ? SDH_INTEN_CDSRC1_Msk : SDH_INTEN_CDSRC_Msk;
    cdsts_msk = (NuSdh->port == SD_PORT1) ? SDH_INTSTS_CDSTS1_Msk : SDH_INTSTS_CDSTS_Msk;
    clkkeep_msk = nu_sdh_clkkeep_msk(NuSdh);

    if ((sdh->INTEN & cdsrc_msk) == cdsrc_msk)
    {
        /* Card detect from GPIO (active-low) */
        i32CD = ((sdh->INTSTS & cdsts_msk) != 0U) ? 0 : 1;
    }
    else
    {
        /* Card detect from DAT3 */
        volatile rt_uint32_t i;

        sdh->CTL |= clkkeep_msk;
        for (i = 0UL; i < 5000UL; i++)
        {
        }
        i32CD = ((sdh->INTSTS & cdsts_msk) == cdsts_msk) ? 1 : 0;
        sdh->CTL &= ~clkkeep_msk;
    }

    return i32CD;
}

static void SDH_Enable(nu_sdh_t NuSdh)
{
    SDH_T *sdh = NuSdh->base;
    rt_uint32_t timeout;
    rt_uint32_t cd_en = 0U;

    sdh->DMACTL |= SDH_DMACTL_DMARST_Msk | SDH_DMACTL_DMAEN_Msk;
    timeout = NU_SDH_POLL_TIMEOUT;
    while (((sdh->DMACTL & SDH_DMACTL_DMARST_Msk) == SDH_DMACTL_DMARST_Msk) && (timeout-- > 0U))
    {
    }
    sdh->DMACTL = SDH_DMACTL_DMAEN_Msk;
    sdh->DMAINTSTS = SDH_DMAINTSTS_ABORTIF_Msk | SDH_DMAINTSTS_WEOTIF_Msk;

    sdh->GCTL = SDH_GCTL_GCTLRST_Msk;
    timeout = NU_SDH_POLL_TIMEOUT;
    while (((sdh->GCTL & SDH_GCTL_GCTLRST_Msk) == SDH_GCTL_GCTLRST_Msk) && (timeout-- > 0U))
    {
    }
    sdh->GCTL = SDH_GCTL_SDEN_Msk;

    if (sdh == SDH1)
    {
#if defined(BSP_USING_SDH0)
        sdh->ECTL &= ~SDH_ECTL_POWEROFF0_Msk;
        cd_en |= SDH_INTEN_CDSRC_Msk | SDH_INTEN_CDIEN_Msk;
#endif
#if defined(BSP_USING_SDH1)
        sdh->ECTL &= ~SDH_ECTL_POWEROFF1_Msk;
        cd_en |= SDH_INTEN_CDSRC1_Msk | SDH_INTEN_CDIEN1_Msk;
#endif
    }

    nu_sdh_select_port(NuSdh);
    sdh->CTL |= SDH_CTL_CTLRST_Msk;
    timeout = NU_SDH_POLL_TIMEOUT;
    while (((sdh->CTL & SDH_CTL_CTLRST_Msk) == SDH_CTL_CTLRST_Msk) && (timeout-- > 0U))
    {
    }

    SDH_CLR_INT_FLAG(sdh, 0xFFFFFFFFUL);
    sdh->INTEN |= cd_en;
    rt_hw_us_delay(500);
    SDH_CLR_INT_FLAG(sdh, SDH_INTSTS_CDIF_Msk | SDH_INTSTS_CDIF1_Msk);
}

static void nu_sdh_sendcmd_done(SDH_T *sdh, struct rt_mmcsd_cmd *cmd)
{
    if (resp_type(cmd) == RESP_R2)
    {
        volatile rt_uint8_t *c = (volatile rt_uint8_t *)&sdh->FB[0];
        int i, j;
        rt_uint32_t tmp[5];

        for (i = 0, j = 0; j < 5; i += 4, j++)
        {
            tmp[j] = ((rt_uint32_t)c[i] << 24) |
                     ((rt_uint32_t)c[i + 1] << 16) |
                     ((rt_uint32_t)c[i + 2] << 8) |
                     (rt_uint32_t)c[i + 3];
        }
        for (i = 0; i < 4; i++)
        {
            cmd->resp[i] = ((tmp[i] & 0x00FFFFFFUL) << 8) |
                           ((tmp[i + 1] & 0xFF000000UL) >> 24);
        }
    }
    else
    {
        cmd->resp[0] = (sdh->RESP0 << 8) | (sdh->RESP1 & 0xFFUL);
        cmd->resp[1] = 0U;
        cmd->resp[2] = 0U;
        cmd->resp[3] = 0U;
    }
}

static int nu_sdh_xfer_data(nu_sdh_t NuSdh, struct rt_mmcsd_data *data)
{
    SDH_T *sdh = NuSdh->base;
    rt_tick_t start_tick = rt_tick_get();

    while (!SDH_GET_INT_FLAG(sdh, SDH_INTSTS_BLKDIF_Msk))
    {
        if (SDH_GET_INT_FLAG(sdh, SDH_INTSTS_DITOIF_Msk) ||
            ((sdh->DMAINTSTS & SDH_DMAINTSTS_ABORTIF_Msk) != 0U) ||
            ((sdh->GINTSTS & SDH_GINTSTS_DTAIF_Msk) != 0U))
        {
            return -RT_EIO;
        }
        if ((rt_tick_get() - start_tick) > rt_tick_from_millisecond(5000))
        {
            return -RT_ETIMEOUT;
        }
    }

    SDH_CLR_INT_FLAG(sdh, SDH_INTSTS_BLKDIF_Msk);

    if ((data->flags & DATA_DIR_WRITE) != 0U)
    {
        rt_uint32_t clkkeep_msk = nu_sdh_clkkeep_msk(NuSdh);

        start_tick = rt_tick_get();
        sdh->CTL |= clkkeep_msk;
        while (!SDH_GET_INT_FLAG(sdh, SDH_INTSTS_DAT0STS_Msk))
        {
            if ((rt_tick_get() - start_tick) > rt_tick_from_millisecond(5000))
            {
                sdh->CTL &= ~clkkeep_msk;
                return -RT_ETIMEOUT;
            }
        }
        sdh->CTL &= ~clkkeep_msk;
    }

    return RT_EOK;
}

static int nu_sdh_wait_response(nu_sdh_t NuSdh, struct rt_mmcsd_cmd *cmd)
{
    SDH_T *sdh = NuSdh->base;
    rt_uint32_t wait_msk = (resp_type(cmd) == RESP_R2) ? SDH_CTL_R2EN_Msk : SDH_CTL_RIEN_Msk;
    rt_uint32_t timeout = NU_SDH_POLL_TIMEOUT;

    while ((sdh->CTL & wait_msk) != 0U)
    {
        if (SDH_GET_INT_FLAG(sdh, SDH_INTSTS_RTOIF_Msk) || (timeout-- == 0U))
        {
            return -RT_ETIMEOUT;
        }
    }

    if (resp_type(cmd) != RESP_R2)
    {
        if ((cmd->cmd_code == 5U) &&
            (NuSdh->u32CmdResp0 == sdh->RESP0) &&
            (NuSdh->u32CmdResp1 == sdh->RESP1))
        {
            return -RT_EIO;
        }
        NuSdh->u32CmdResp0 = sdh->RESP0;
        NuSdh->u32CmdResp1 = sdh->RESP1;
    }

    nu_sdh_sendcmd_done(sdh, cmd);
    return RT_EOK;
}

static int nu_sdh_check_crc(SDH_T *sdh, struct rt_mmcsd_cmd *cmd)
{
    rt_uint32_t u32INTSTS;

    if (!SDH_GET_INT_FLAG(sdh, SDH_INTSTS_CRCIF_Msk))
    {
        return RT_EOK;
    }

    u32INTSTS = sdh->INTSTS;
    SDH_CLR_INT_FLAG(sdh, SDH_INTSTS_CRCIF_Msk);

    if ((resp_type(cmd) != RESP_R3) && ((u32INTSTS & SDH_INTSTS_CRC7_Msk) == 0U))
    {
        LOG_E("CRC7 error (cmd=%u, resp_type=%u)", (unsigned int)cmd->cmd_code, (unsigned int)resp_type(cmd));
        return -RT_EIO;
    }

    if ((u32INTSTS & SDH_INTSTS_CRC16_Msk) == 0U)
    {
        LOG_E("CRC16 error (cmd=%u)", (unsigned int)cmd->cmd_code);
        return -RT_EIO;
    }

    return RT_EOK;
}

static int nu_sdh_sendcmd(struct rt_mmcsd_host *host, struct rt_mmcsd_cmd *cmd, struct rt_mmcsd_data *data)
{
    int ret;
    nu_sdh_t NuSdh = (nu_sdh_t)host->private_data;
    SDH_T *sdh = NuSdh->base;
    rt_uint32_t timeout;
    rt_uint32_t ctl = nu_sdh_port_ctl_bits(NuSdh);
    rt_uint32_t tout = 0U;

    if (host->io_cfg.bus_width == MMCSD_BUS_WIDTH_4)
    {
        ctl |= SDH_CTL_DBW_Msk;
    }
    else if (host->io_cfg.bus_width != MMCSD_BUS_WIDTH_1)
    {
        return -RT_EINVAL;
    }

    sdh->DMACTL |= SDH_DMACTL_DMARST_Msk | SDH_DMACTL_DMAEN_Msk;
    timeout = NU_SDH_POLL_TIMEOUT;
    while (((sdh->DMACTL & SDH_DMACTL_DMARST_Msk) == SDH_DMACTL_DMARST_Msk) && (timeout-- > 0U))
    {
    }

    sdh->DMACTL = SDH_DMACTL_DMAEN_Msk;
    sdh->DMAINTSTS = SDH_DMAINTSTS_ABORTIF_Msk | SDH_DMAINTSTS_WEOTIF_Msk;

    if (resp_type(cmd) != RESP_NONE)
    {
        ctl |= (resp_type(cmd) == RESP_R2) ? SDH_CTL_R2EN_Msk : SDH_CTL_RIEN_Msk;
        tout = 0xFFFFU;
    }
    ctl |= ((9UL << SDH_CTL_SDNWR_Pos) | (1UL << SDH_CTL_BLKCNT_Pos));
    ctl |= (((rt_uint32_t)cmd->cmd_code << SDH_CTL_CMDCODE_Pos) | SDH_CTL_COEN_Msk);

    if (data != RT_NULL)
    {
        if ((data->blksize == 0U) || (data->blksize > 0x200U) || (data->blks == 0U) || (data->blks >= 256U))
        {
            LOG_E("Invalid block transfer: blksize=%u, blks=%u",
                  (unsigned int)data->blksize, (unsigned int)data->blks);
            return -RT_EINVAL;
        }

        sdh->BLEN = data->blksize - 1U;
        ctl = (ctl & ~SDH_CTL_BLKCNT_Msk) | ((rt_uint32_t)data->blks << SDH_CTL_BLKCNT_Pos);
        if ((data->flags & DATA_DIR_READ) != 0U)
        {
            tout = 0xFFFFFFU;
            ctl |= SDH_CTL_DIEN_Msk;
            sdh->DMASA = NU_SDH_DMA_PHYS(data->buf);
        }
        else if ((data->flags & DATA_DIR_WRITE) != 0U)
        {
            ctl |= SDH_CTL_DOEN_Msk;
            sdh->DMASA = NU_SDH_DMA_PHYS(data->buf);
        }
    }

    SDH_CLR_INT_FLAG(sdh, SDH_INTSTS_RTOIF_Msk | SDH_INTSTS_DITOIF_Msk | SDH_INTSTS_BLKDIF_Msk | SDH_INTSTS_CRCIF_Msk);
    sdh->TOUT = tout;
    sdh->CMDARG = cmd->arg;
    sdh->CTL = ctl;

    timeout = NU_SDH_POLL_TIMEOUT;
    while (((sdh->CTL & SDH_CTL_COEN_Msk) == SDH_CTL_COEN_Msk) && (timeout-- > 0U))
    {
    }
    if (timeout == 0U)
    {
        ret = -RT_ETIMEOUT;
        goto exit_nu_sdh_sendcmd;
    }

    if (resp_type(cmd) != RESP_NONE)
    {
        ret = nu_sdh_wait_response(NuSdh, cmd);
        if (ret != RT_EOK)
        {
            goto exit_nu_sdh_sendcmd;
        }
    }

    if (data != RT_NULL)
    {
        ret = nu_sdh_xfer_data(NuSdh, data);
        if (ret != RT_EOK)
        {
            goto exit_nu_sdh_sendcmd;
        }

        ret = SDH_GetBusStatus(NuSdh, 0U);
        if (ret != RT_EOK)
        {
            LOG_E("Card busy timeout (%d)", ret);
            ret = -RT_EBUSY;
            goto exit_nu_sdh_sendcmd;
        }
    }

    ret = nu_sdh_check_crc(sdh, cmd);
    if (ret != RT_EOK)
    {
        goto exit_nu_sdh_sendcmd;
    }

    return RT_EOK;

exit_nu_sdh_sendcmd:
    LOG_D("[%s] cmd=%u err=%d", NuSdh->name, (unsigned int)cmd->cmd_code, ret);
    cmd->resp[0] = 0U;
    cmd->resp[1] = 0U;
    cmd->resp[2] = 0U;
    cmd->resp[3] = 0U;
    sdh->TOUT = 0U;
    {
        rt_uint32_t saved_ctl = sdh->CTL & (SDH_CTL_SDPORT_Msk | SDH_CTL_DBW_Msk);
        sdh->CTL = saved_ctl | SDH_CTL_CTLRST_Msk;
        timeout = NU_SDH_POLL_TIMEOUT;
        while (((sdh->CTL & SDH_CTL_CTLRST_Msk) == SDH_CTL_CTLRST_Msk) && (timeout-- > 0U))
        {
        }
        sdh->CTL = saved_ctl;
    }
    SDH_CLR_INT_FLAG(sdh, SDH_INTSTS_RTOIF_Msk | SDH_INTSTS_DITOIF_Msk |
                          SDH_INTSTS_BLKDIF_Msk | SDH_INTSTS_CRCIF_Msk);

    return ret;
}

static void nu_sdh_request(struct rt_mmcsd_host *host, struct rt_mmcsd_req *req)
{
    nu_sdh_t NuSdh;

    RT_ASSERT(host != RT_NULL);
    RT_ASSERT(req != RT_NULL);

    NuSdh = (nu_sdh_t)host->private_data;
    nu_sdh_lock(NuSdh);

    if (!SDH_GetCD(NuSdh))
    {
        if (req->cmd != RT_NULL)
        {
            req->cmd->err = -RT_EIO;
        }
        goto exit_nu_sdh_request;
    }

    if (NuSdh->u32CurClk != 0U)
    {
        SDH_Set_clock(NuSdh->base, NuSdh->u32CurClk);
    }

    if (req->cmd != RT_NULL)
    {
        struct rt_mmcsd_cmd *cmd = req->cmd;
        struct rt_mmcsd_data *data = req->data;

        if (data != RT_NULL)
        {
            rt_uint32_t size = data->blksize * data->blks;
            rt_bool_t is_nonaligned;
            rt_uint32_t *org_data_buf = data->buf;

            RT_ASSERT(org_data_buf != RT_NULL);

            is_nonaligned = ((((rt_ubase_t)data->buf & (SDH_ALIGN_LEN - 1U)) != 0U) ||
                             ((size & (SDH_ALIGN_LEN - 1U)) != 0U))
                                ? RT_TRUE
                                : RT_FALSE;
            if (is_nonaligned)
            {
                if (size > SDH_BUFF_SIZE)
                {
                    cmd->err = -RT_EINVAL;
                    goto exit_nu_sdh_request;
                }
                data->buf = (rt_uint32_t *)NuSdh->cachebuf;
                if ((data->flags & DATA_DIR_WRITE) != 0U)
                {
                    rt_memcpy(data->buf, org_data_buf, size);
                }
            }

#if defined(RT_USING_CACHE)
            {
                rt_uint32_t cache_size = RT_ALIGN(size, SDH_ALIGN_LEN);

                if ((data->flags & DATA_DIR_WRITE) != 0U)
                {
                    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, (void *)data->buf, (int)cache_size);
                }
                else
                {
                    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)data->buf, (int)cache_size);
                }

                cmd->err = nu_sdh_sendcmd(host, cmd, data);

                if ((data->flags & DATA_DIR_READ) != 0U)
                {
                    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, (void *)data->buf, (int)cache_size);
                }
            }
#else
            cmd->err = nu_sdh_sendcmd(host, cmd, data);
#endif

            if ((cmd->err == RT_EOK) && is_nonaligned && ((data->flags & DATA_DIR_READ) != 0U))
            {
                rt_memcpy(org_data_buf, data->buf, size);
            }
            data->buf = org_data_buf;
        }
        else
        {
            cmd->err = nu_sdh_sendcmd(host, cmd, RT_NULL);
        }
    }

    if (req->stop != RT_NULL)
    {
        req->stop->err = nu_sdh_sendcmd(host, req->stop, RT_NULL);
    }

exit_nu_sdh_request:
    nu_sdh_unlock(NuSdh);
    mmcsd_req_complete(host);
}

static void nu_sdh_iocfg(struct rt_mmcsd_host *host, struct rt_mmcsd_io_cfg *io_cfg)
{
    nu_sdh_t NuSdh;
    SDH_T *sdh;
    rt_uint32_t clk;

    RT_ASSERT(host != RT_NULL);
    RT_ASSERT(io_cfg != RT_NULL);

    NuSdh = (nu_sdh_t)host->private_data;
    sdh = NuSdh->base;
    clk = io_cfg->clock;

    nu_sdh_lock(NuSdh);
    nu_sdh_select_port(NuSdh);

    if (clk > host->freq_max)
    {
        clk = host->freq_max;
    }
    if (clk < host->freq_min)
    {
        clk = host->freq_min;
    }

    if (NuSdh->u32CurClk != (clk / 1000U))
    {
        NuSdh->u32CurClk = clk / 1000U;
        SDH_Set_clock(sdh, NuSdh->u32CurClk);
    }

    if ((io_cfg->power_mode == MMCSD_POWER_UP) && (clk <= 400000U))
    {
        rt_uint32_t timeout = NU_SDH_POLL_TIMEOUT;

        sdh->CTL |= SDH_CTL_CLK74OEN_Msk;
        while (((sdh->CTL & SDH_CTL_CLK74OEN_Msk) == SDH_CTL_CLK74OEN_Msk) && (timeout-- > 0U))
        {
        }
    }

    switch (io_cfg->bus_width)
    {
    case MMCSD_BUS_WIDTH_1:
        SDH_SetBusWidth(NuSdh, 1U);
        break;
    case MMCSD_BUS_WIDTH_4:
        SDH_SetBusWidth(NuSdh, 4U);
        break;
    default:
        break;
    }

    nu_sdh_unlock(NuSdh);
}

static rt_int32_t nu_sdh_card_detect(struct rt_mmcsd_host *host)
{
    nu_sdh_t NuSdh;

    RT_ASSERT(host != RT_NULL);
    NuSdh = (nu_sdh_t)host->private_data;

    return SDH_GetCD(NuSdh);
}

static void nu_sdh_notify_cd(nu_sdh_t NuSdh)
{
    rt_tick_t cur_tick = rt_tick_get();
    rt_tick_t diff_tick = cur_tick - NuSdh->LastNotice;

    if ((NuSdh->LastNotice == 0U) || (diff_tick > (RT_TICK_PER_SECOND / 5U)))
    {
        NuSdh->LastNotice = cur_tick;
        if (NuSdh->host != RT_NULL)
        {
            mmcsd_change(NuSdh->host);
        }
    }
}

static void nu_sdh_isr(int vector, void *param)
{
    nu_sdh_t NuSdh = (nu_sdh_t)param;
    SDH_T *sdh = NuSdh->base;
    rt_uint32_t isr = sdh->INTSTS;

    RT_UNUSED(vector);

    if ((sdh->GINTSTS & SDH_GINTSTS_DTAIF_Msk) != 0U)
    {
        sdh->DMAINTSTS = SDH_DMAINTSTS_ABORTIF_Msk;
        sdh->DMACTL |= SDH_DMACTL_DMARST_Msk;
        sdh->GCTL |= SDH_GCTL_GCTLRST_Msk;
    }

    if ((isr & SDH_INTSTS_CDIF_Msk) != 0U)
    {
        int i;

        for (i = (SDH_START + 1); i < SDH_CNT; i++)
        {
            if ((nu_sdh_arr[i].base == sdh) && (nu_sdh_arr[i].port == SD_PORT0))
            {
                nu_sdh_notify_cd(&nu_sdh_arr[i]);
            }
        }
        SDH_CLR_INT_FLAG(sdh, SDH_INTSTS_CDIF_Msk);
    }

    if ((isr & SDH_INTSTS_CDIF1_Msk) != 0U)
    {
        int i;

        for (i = (SDH_START + 1); i < SDH_CNT; i++)
        {
            if ((nu_sdh_arr[i].base == sdh) && (nu_sdh_arr[i].port == SD_PORT1))
            {
                nu_sdh_notify_cd(&nu_sdh_arr[i]);
            }
        }
        SDH_CLR_INT_FLAG(sdh, SDH_INTSTS_CDIF1_Msk);
    }
}

static void nu_sdh_irq_update(struct rt_mmcsd_host *host, rt_int32_t enable)
{
    nu_sdh_t NuSdh = (nu_sdh_t)host->private_data;
    SDH_T *sdh = NuSdh->base;
    rt_uint32_t cdien_msk;

    if (NuSdh->is_emmc)
    {
        return;
    }

    cdien_msk = (NuSdh->port == SD_PORT1) ? SDH_INTEN_CDIEN1_Msk : SDH_INTEN_CDIEN_Msk;
    if (enable)
    {
        SDH_ENABLE_INT(sdh, cdien_msk);
    }
    else
    {
        SDH_DISABLE_INT(sdh, cdien_msk);
    }
}

static const struct rt_mmcsd_host_ops s_nu_sdio_ops = {
    nu_sdh_request,
    nu_sdh_iocfg,
    nu_sdh_card_detect,
    nu_sdh_irq_update,
};

#if defined(RT_USING_DFS)
static void nu_sdio_auto_mount_thread(void *parameter)
{
    RT_UNUSED(parameter);

    while (1)
    {
        int evt = mmcsd_wait_cd_changed(RT_WAITING_FOREVER);
        int i;

        if ((evt != MMCSD_HOST_PLUGED) && (evt != MMCSD_HOST_UNPLUGED))
        {
            continue;
        }

        for (i = (SDH_START + 1); i < SDH_CNT; i++)
        {
            nu_sdh_t NuSdh = &nu_sdh_arr[i];

            if ((NuSdh->host == RT_NULL) || (NuSdh->mnt_point == RT_NULL))
            {
                continue;
            }

            if ((NuSdh->host->card != RT_NULL) && !NuSdh->mounted)
            {
                char part_name[RT_NAME_MAX];
                const char *dev_name = NuSdh->host->name;

                rt_snprintf(part_name, sizeof(part_name), "%s0", NuSdh->host->name);
                if (rt_device_find(part_name) != RT_NULL)
                {
                    dev_name = part_name;
                }

                if (dfs_mount(dev_name, NuSdh->mnt_point, "elm", 0, RT_NULL) == 0)
                {
                    NuSdh->mounted = RT_TRUE;
                    LOG_I("Mounted %s on %s", dev_name, NuSdh->mnt_point);
                }
            }
            else if ((NuSdh->host->card == RT_NULL) && NuSdh->mounted)
            {
                if (dfs_unmount(NuSdh->mnt_point) == 0)
                {
                    LOG_I("Unmounted %s", NuSdh->mnt_point);
                }
                NuSdh->mounted = RT_FALSE;
            }
        }
    }
}
#endif /* defined(RT_USING_DFS) */

static void nu_sdh_host_init(nu_sdh_t sdh, int idx)
{
    struct rt_mmcsd_host *host = mmcsd_alloc_host();
    RT_ASSERT(host != RT_NULL);

    if (idx > 0)
    {
        rt_snprintf(host->name, sizeof(host->name), "sd%d_", idx);
    }

    host->ops = &s_nu_sdio_ops;
    host->freq_min = 300U * 1000U;
    host->freq_max = 50U * 1000U * 1000U;
    host->valid_ocr = VDD_26_27 | VDD_27_28 | VDD_28_29 | VDD_29_30 |
                      VDD_30_31 | VDD_31_32 | VDD_32_33 | VDD_33_34;
    host->flags = MMCSD_BUSWIDTH_4 | MMCSD_MUTBLKWRITE | MMCSD_SUP_HIGHSPEED;

    host->max_seg_size = SDH_BUFF_SIZE;
    host->max_dma_segs = 1U;
    host->max_blk_size = SDH_BLOCK_SIZE;
    host->max_blk_count = SDH_BUFF_SIZE / SDH_BLOCK_SIZE;

    host->private_data = sdh;
    sdh->host = host;

    if (SDH_GetCD(sdh))
    {
        mmcsd_change(host);
    }
}

static int rt_hw_sdh_init(void)
{
    int i;
    rt_bool_t sdh1_inited = RT_FALSE;

#if defined(NU_SDH1_SHARED)
    rt_mutex_init(&s_sdh1_lock, "sdh1_lk", RT_IPC_FLAG_PRIO);
#endif

    for (i = (SDH_START + 1); i < SDH_CNT; i++)
    {
        nu_sdh_t sdh = &nu_sdh_arr[i];

        if ((sdh->base != SDH1) || !sdh1_inited)
        {
            nu_sys_ipclk_enable(sdh->clkidx);
            nu_sys_ip_reset(sdh->rstidx);
            SDH_Enable(sdh);

            rt_hw_interrupt_install(sdh->irqn, nu_sdh_isr, sdh, sdh->name);
            rt_hw_interrupt_umask(sdh->irqn);

            if (sdh->base == SDH1)
            {
                sdh1_inited = RT_TRUE;
            }
        }

        nu_sdh_host_init(sdh, i);
    }

#if defined(RT_USING_DFS)
    {
        rt_thread_t tid = rt_thread_create("sdio_mnt",
                                           nu_sdio_auto_mount_thread,
                                           RT_NULL,
                                           2048,
                                           RT_THREAD_PRIORITY_MAX - 2,
                                           10);
        if (tid != RT_NULL)
        {
            rt_thread_startup(tid);
        }
    }
#endif

    return RT_EOK;
}
INIT_DEVICE_EXPORT(rt_hw_sdh_init);

/* Other Implementations (MSH commands) --------------------------------------*/
void nu_sd_attach(void)
{
    int i;

    for (i = (SDH_START + 1); i < SDH_CNT; i++)
    {
        if (nu_sdh_arr[i].host != RT_NULL)
        {
            rt_bool_t present = (SDH_GetCD(&nu_sdh_arr[i]) != 0) ? RT_TRUE : RT_FALSE;
            rt_bool_t attached = (nu_sdh_arr[i].host->card != RT_NULL) ? RT_TRUE : RT_FALSE;

            if (present != attached)
            {
                mmcsd_change(nu_sdh_arr[i].host);
            }
        }
    }
}
MSH_CMD_EXPORT(nu_sd_attach, attach sdcard);

void nu_sd_regdump(void)
{
    int i;

    for (i = (SDH_START + 1); i < SDH_CNT; i++)
    {
        if (nu_sdh_arr[i].host != RT_NULL)
        {
            LOG_HEX("sdh_reg", 16, (void *)nu_sdh_arr[i].base, sizeof(SDH_T));
        }
    }
}
MSH_CMD_EXPORT(nu_sd_regdump, dump sdh registers);

#endif /* defined(BSP_USING_SDH) && defined(RT_USING_SDIO) */
