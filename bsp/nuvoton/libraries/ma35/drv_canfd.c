/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_CANFD)

#include "NuMicro.h"
#include "drv_sys.h"
#include "drv_common.h"
#include "nu_bitutil.h"
#include <rtdevice.h>
#include <rthw.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.canfd"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

/* Message RAM allocation limits per CANFD controller instance */
#define NU_CANFD_SID_FILTER_NUM (8U)
#define NU_CANFD_XID_FILTER_NUM (8U)
#define NU_CANFD_MAX_HDR_NUM    (NU_CANFD_SID_FILTER_NUM + NU_CANFD_XID_FILTER_NUM)
#define NU_CANFD_RX_FIFO0_NUM   (16U)
#define NU_CANFD_MIN_TX_BUF_NUM (4U)

/* Default config for can_configure structure */
#define NU_CANFD_CONFIG_DEFAULT                        \
    {                                                  \
        CAN1MBaud,          /* 1M bits/s       */      \
        RT_CANMSG_BOX_SZ,   /* message box max size */ \
        RT_CANSND_BOX_NUM,  /* message box number   */ \
        RT_CAN_MODE_NORMAL, /* Normal mode     */      \
        0,                  /* privmode        */      \
        0,                  /* reserved        */      \
        100,                /* Timeout Tick    */      \
    }

/* Types / Structures ---------------------------------------------------------*/
enum
{
    CANFD_START = -1,
#if defined(BSP_USING_CANFD0)
    CANFD0_IDX,
#endif
#if defined(BSP_USING_CANFD1)
    CANFD1_IDX,
#endif
#if defined(BSP_USING_CANFD2)
    CANFD2_IDX,
#endif
#if defined(BSP_USING_CANFD3)
    CANFD3_IDX,
#endif
    CANFD_CNT
};

struct nu_canfd
{
    struct rt_can_device dev;
    char *name;
    CANFD_T *base;
    uint32_t rstidx;
    IRQn_Type irqn0;
    IRQn_Type irqn1;
    rt_uint32_t int_flag;
    rt_uint32_t tx_pending_mask;
    struct rt_spinlock lock;
#if defined(RT_CAN_USING_HDR)
    rt_int8_t sid_hdr_map[NU_CANFD_SID_FILTER_NUM];
    rt_int8_t xid_hdr_map[NU_CANFD_XID_FILTER_NUM];
    rt_uint32_t sid_rmt_mask;
    rt_uint32_t xid_rmt_mask;
#endif
    CANFD_FD_T sCANFD_Config;
};
typedef struct nu_canfd *nu_canfd_t;

/* Static Function Prototypes ------------------------------------------------*/
static rt_err_t nu_canfd_configure(struct rt_can_device *can, struct can_configure *cfg);
static rt_err_t nu_canfd_control(struct rt_can_device *can, int cmd, void *arg);
static rt_ssize_t nu_canfd_sendmsg(struct rt_can_device *can, const void *buf, rt_uint32_t boxno);
static rt_ssize_t nu_canfd_sendmsg_nonblocking(struct rt_can_device *can, const void *buf);
static rt_ssize_t nu_canfd_recvmsg(struct rt_can_device *can, void *buf, rt_uint32_t boxno);
static void nu_canfd_kick_nb_tx(nu_canfd_t psNuCANFD);

/* Static Variables ----------------------------------------------------------*/
static struct nu_canfd nu_canfd_arr[] =
{
#if defined(BSP_USING_CANFD0)
    {
        .name = "canfd0",
        .base = CANFD0,
        .rstidx = CANFD0_RST,
        .irqn0 = CANFD00_IRQn,
        .irqn1 = CANFD01_IRQn,
    },
#endif
#if defined(BSP_USING_CANFD1)
    {
        .name = "canfd1",
        .base = CANFD1,
        .rstidx = CANFD1_RST,
        .irqn0 = CANFD10_IRQn,
        .irqn1 = CANFD11_IRQn,
    },
#endif
#if defined(BSP_USING_CANFD2)
    {
        .name = "canfd2",
        .base = CANFD2,
        .rstidx = CANFD2_RST,
        .irqn0 = CANFD20_IRQn,
        .irqn1 = CANFD21_IRQn,
    },
#endif
#if defined(BSP_USING_CANFD3)
    {
        .name = "canfd3",
        .base = CANFD3,
        .rstidx = CANFD3_RST,
        .irqn0 = CANFD30_IRQn,
        .irqn1 = CANFD31_IRQn,
    },
#endif
};

static const struct rt_can_ops nu_canfd_ops =
{
    .configure = nu_canfd_configure,
    .control = nu_canfd_control,
    .sendmsg = nu_canfd_sendmsg,
    .recvmsg = nu_canfd_recvmsg,
    .sendmsg_nonblocking = nu_canfd_sendmsg_nonblocking,
};

static const struct can_configure nu_canfd_default_config = NU_CANFD_CONFIG_DEFAULT;

/* Functions Implementation --------------------------------------------------*/
static void nu_canfd_update_lec_stats(struct rt_can_device *can, rt_uint32_t lec)
{
    switch (lec)
    {
    case RT_CAN_BUS_BIT_PAD_ERR:
        can->status.bitpaderrcnt++;
        break;
    case RT_CAN_BUS_FORMAT_ERR:
        can->status.formaterrcnt++;
        break;
    case RT_CAN_BUS_ACK_ERR:
        can->status.ackerrcnt++;
        break;
    case RT_CAN_BUS_IMPLICIT_BIT_ERR:
    case RT_CAN_BUS_EXPLICIT_BIT_ERR:
        can->status.biterrcnt++;
        break;
    case RT_CAN_BUS_CRC_ERR:
        can->status.crcerrcnt++;
        break;
    default:
        break;
    }

    if (lec <= RT_CAN_BUS_CRC_ERR)
    {
        can->status.lasterrtype = lec;
    }
}

static void nu_canfd_notify_tx_mask(nu_canfd_t psNuCANFD, rt_uint32_t mask, rt_uint32_t event_type)
{
    while (mask != 0U)
    {
        rt_uint32_t boxno = (rt_uint32_t)nu_ctz(mask);
        mask &= (mask - 1U);
        rt_hw_can_isr(&psNuCANFD->dev, (int)(event_type | (boxno << 8)));
    }
}

static void nu_canfd_isr(int vector, void *param)
{
    nu_canfd_t psNuCANFD = (nu_canfd_t)param;
    CANFD_T *base = psNuCANFD->base;
    rt_uint32_t u32Status = base->IR;

    RT_UNUSED(vector);

    if (u32Status == 0U)
    {
        return;
    }

    CANFD_ClearStatusFlag(base, u32Status);

    if ((u32Status & CANFD_IR_TC_Msk) != 0U)
    {
        rt_base_t level = rt_spin_lock_irqsave(&psNuCANFD->lock);
        rt_uint32_t tx_done = psNuCANFD->tx_pending_mask & base->TXBTO;
        psNuCANFD->tx_pending_mask &= ~tx_done;
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

        if ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_TX) != 0U)
        {
            nu_canfd_notify_tx_mask(psNuCANFD, tx_done, RT_CAN_EVENT_TX_DONE);
        }
    }

    if (((u32Status & (CANFD_IR_RF0N_Msk | CANFD_IR_RF0L_Msk)) != 0U) &&
        ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_RX) != 0U))
    {
        rt_bool_t rx_overflow = ((u32Status & CANFD_IR_RF0L_Msk) != 0U) ? RT_TRUE : RT_FALSE;
        rt_uint32_t rx_fill = (base->RXF0S & CANFD_RXF0S_F0FL_Msk) >> CANFD_RXF0S_F0FL_Pos;

        if (rx_fill > psNuCANFD->sCANFD_Config.sElemSize.u32RxFifo0)
        {
            rx_fill = psNuCANFD->sCANFD_Config.sElemSize.u32RxFifo0;
        }

        if (rx_overflow)
        {
            rt_hw_can_isr(&psNuCANFD->dev, RT_CAN_EVENT_RXOF_IND | (CAN_RX_FIFO0 << 8));
            if (rx_fill > 0U)
            {
                rx_fill--;
            }
        }

        while (rx_fill > 0U)
        {
            rt_hw_can_isr(&psNuCANFD->dev, RT_CAN_EVENT_RX_IND | (CAN_RX_FIFO0 << 8));
            rx_fill--;
        }
    }

    if ((u32Status & CANFD_IR_TCF_Msk) != 0U)
    {
        rt_base_t level = rt_spin_lock_irqsave(&psNuCANFD->lock);
        rt_uint32_t tx_fail = psNuCANFD->tx_pending_mask & base->TXBCF;
        psNuCANFD->tx_pending_mask &= ~tx_fail;
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

        if ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_TX) != 0U)
        {
            nu_canfd_notify_tx_mask(psNuCANFD, tx_fail, RT_CAN_EVENT_TX_FAIL);
        }
    }

    if ((u32Status & (CANFD_IR_PEA_Msk | CANFD_IR_PED_Msk | CANFD_IR_BO_Msk)) != 0U)
    {
        rt_uint32_t u32Psr = base->PSR;

        if ((u32Status & CANFD_IR_PEA_Msk) != 0U)
        {
            nu_canfd_update_lec_stats(&psNuCANFD->dev, (u32Psr & CANFD_PSR_LEC_Msk) >> CANFD_PSR_LEC_Pos);
        }
        if ((u32Status & CANFD_IR_PED_Msk) != 0U)
        {
            nu_canfd_update_lec_stats(&psNuCANFD->dev, (u32Psr & CANFD_PSR_DLEC_Msk) >> CANFD_PSR_DLEC_Pos);
        }

        if (((u32Status & CANFD_IR_BO_Msk) != 0U) && ((u32Psr & CANFD_PSR_BO_Msk) != 0U))
        {
            rt_base_t level = rt_spin_lock_irqsave(&psNuCANFD->lock);
            rt_uint32_t tx_aborted = psNuCANFD->tx_pending_mask & (~base->TXBRP);
            psNuCANFD->tx_pending_mask &= ~tx_aborted;
            rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

            if ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_TX) != 0U)
            {
                nu_canfd_notify_tx_mask(psNuCANFD, tx_aborted, RT_CAN_EVENT_TX_FAIL);
            }
            base->CCCR &= ~(CANFD_CCCR_CCE_Msk | CANFD_CCCR_INIT_Msk);
        }
    }
}

static void nu_canfd_ie(nu_canfd_t psNuCANFD)
{
    CANFD_T *base = psNuCANFD->base;
    rt_uint32_t u32CanFDIE = 0U;

    if ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_RX) != 0U)
    {
        u32CanFDIE |= (CANFD_IE_RF0NE_Msk | CANFD_IE_RF0LE_Msk);
    }

    if ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_TX) != 0U)
    {
        u32CanFDIE |= (CANFD_IE_TCE_Msk | CANFD_IE_TCFE_Msk);
    }

    if ((psNuCANFD->int_flag & RT_DEVICE_CAN_INT_ERR) != 0U)
    {
        u32CanFDIE |= (CANFD_IE_BOE_Msk | CANFD_IE_EPE_Msk | CANFD_IE_EWE_Msk |
                       CANFD_IE_ELOE_Msk | CANFD_IE_PEAE_Msk | CANFD_IE_PEDE_Msk);
    }

    CANFD_DisableInt(base, 0xFFFFFFFFUL, 0U, CANFD_TXBTIE_TIEn_Msk, CANFD_TXBCIE_CFIEn_Msk);
    if (u32CanFDIE != 0U)
    {
        rt_uint32_t tx_ie = ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_TX) != 0U) ? CANFD_TXBTIE_TIEn_Msk : 0U;
        rt_uint32_t txc_ie = ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_TX) != 0U) ? CANFD_TXBCIE_CFIEn_Msk : 0U;
        CANFD_EnableInt(base, u32CanFDIE, 0U, tx_ie, txc_ie);
        rt_hw_interrupt_umask(psNuCANFD->irqn0);
        rt_hw_interrupt_umask(psNuCANFD->irqn1);
    }
    else
    {
        rt_hw_interrupt_mask(psNuCANFD->irqn0);
        rt_hw_interrupt_mask(psNuCANFD->irqn1);
    }
}

#if defined(RT_CAN_USING_HDR)
static void nu_canfd_detach_hdr_slot(struct rt_can_hdr *hdr_slot, rt_bool_t clear_connected)
{
    while (!rt_list_isempty(&hdr_slot->list))
    {
        struct rt_can_msg_list *listmsg = rt_list_entry(hdr_slot->list.next, struct rt_can_msg_list, hdrlist);
        rt_list_remove(&listmsg->hdrlist);
        listmsg->owner = RT_NULL;
    }
    hdr_slot->msgs = 0U;
    if (clear_connected)
    {
        hdr_slot->connected = 0U;
    }
}

static void nu_canfd_clear_hw_filters(nu_canfd_t psNuCANFD)
{
    CANFD_T *base = psNuCANFD->base;
    CANFD_SID_FILTER_T sStdDis = { 0 };
    CANFD_XID_FILTER_T sXidDis = { 0 };
    rt_uint32_t idx;

    sStdDis.SFEC = eCANFD_FLTR_ELEM_DIS;
    sXidDis.EFEC = eCANFD_FLTR_ELEM_DIS;
    psNuCANFD->sid_rmt_mask = 0U;
    psNuCANFD->xid_rmt_mask = 0U;

    for (idx = 0U; idx < NU_CANFD_SID_FILTER_NUM; idx++)
    {
        psNuCANFD->sid_hdr_map[idx] = -1;
        CANFD_Transfer(base, eCANFD_MSG_SID, &sStdDis, idx);
    }

    for (idx = 0U; idx < NU_CANFD_XID_FILTER_NUM; idx++)
    {
        psNuCANFD->xid_hdr_map[idx] = -1;
        CANFD_Transfer(base, eCANFD_MSG_XID, &sXidDis, idx);
    }
}

static void nu_canfd_write_filter_item(nu_canfd_t psNuCANFD,
                                       const struct rt_can_filter_item *item,
                                       rt_uint32_t *sid_idx,
                                       rt_uint32_t *xid_idx)
{
    CANFD_T *base = psNuCANFD->base;
    rt_bool_t accepts_rmt = ((item->rtr != 0U) || (item->mode != RT_CAN_MODE_MASK)) ? RT_TRUE : RT_FALSE;

    if (item->ide == RT_CAN_STDID)
    {
        CANFD_SID_FILTER_T sStdFilter = { 0 };
        rt_uint32_t idx = (*sid_idx)++;

        sStdFilter.SFID1 = item->id & RT_CAN_STD_ID_MASK;
        sStdFilter.SFID2 = (item->mode == RT_CAN_MODE_LIST)
                               ? RT_CAN_STD_ID_MASK
                               : (item->mask & RT_CAN_STD_ID_MASK);
        sStdFilter.SFEC = eCANFD_FLTR_ELEM_STO_FIFO0;
        sStdFilter.SFT = eCANFD_SID_FLTR_TYPE_CLASSIC;
        psNuCANFD->sid_hdr_map[idx] = (rt_int8_t)item->hdr_bank;
        if (accepts_rmt)
        {
            psNuCANFD->sid_rmt_mask |= (1UL << idx);
        }
        else
        {
            psNuCANFD->sid_rmt_mask &= ~(1UL << idx);
        }
        CANFD_Transfer(base, eCANFD_MSG_SID, &sStdFilter, idx);
    }
    else
    {
        CANFD_XID_FILTER_T sXidFilter = { 0 };
        rt_uint32_t idx = (*xid_idx)++;

        sXidFilter.EFID1 = item->id & RT_CAN_EXT_ID_MASK;
        sXidFilter.EFID2 = (item->mode == RT_CAN_MODE_LIST)
                               ? RT_CAN_EXT_ID_MASK
                               : (item->mask & RT_CAN_EXT_ID_MASK);
        sXidFilter.EFEC = eCANFD_FLTR_ELEM_STO_FIFO0;
        sXidFilter.EFT = eCANFD_XID_FLTR_TYPE_CLASSIC;
        psNuCANFD->xid_hdr_map[idx] = (rt_int8_t)item->hdr_bank;
        if (accepts_rmt)
        {
            psNuCANFD->xid_rmt_mask |= (1UL << idx);
        }
        else
        {
            psNuCANFD->xid_rmt_mask &= ~(1UL << idx);
        }
        CANFD_Transfer(base, eCANFD_MSG_XID, &sXidFilter, idx);
    }
}

static void nu_canfd_apply_gfc(nu_canfd_t psNuCANFD,
                               rt_bool_t has_std,
                               rt_bool_t has_ext,
                               rt_bool_t allow_rmt_std,
                               rt_bool_t allow_rmt_ext)
{
    CANFD_T *base = psNuCANFD->base;

    if (has_std || has_ext)
    {
        CANFD_SetGFC(base,
                     eCANFD_REJ_NON_MATCH_FRM,
                     eCANFD_REJ_NON_MATCH_FRM,
                     (!has_std || !allow_rmt_std) ? 1U : 0U,
                     (!has_ext || !allow_rmt_ext) ? 1U : 0U);
    }
    else
    {
        CANFD_SetGFC(base, eCANFD_ACC_NON_MATCH_FRM_RX_FIFO0, eCANFD_ACC_NON_MATCH_FRM_RX_FIFO0, 0U, 0U);
    }
}

static void nu_canfd_restore_hdr_filters(nu_canfd_t psNuCANFD)
{
    struct rt_can_device *can = &psNuCANFD->dev;
    rt_uint32_t sid_idx = 0U;
    rt_uint32_t xid_idx = 0U;

    nu_canfd_clear_hw_filters(psNuCANFD);

    if (can->hdr != RT_NULL)
    {
        rt_uint32_t bank;
        for (bank = 0U; bank < can->config.maxhdr; bank++)
        {
            if (can->hdr[bank].connected != 0U)
            {
                const struct rt_can_filter_item *item = &can->hdr[bank].filter;

                if ((item->ide == RT_CAN_STDID) && (sid_idx < psNuCANFD->sCANFD_Config.sElemSize.u32SIDFC))
                {
                    nu_canfd_write_filter_item(psNuCANFD, item, &sid_idx, &xid_idx);
                }
                else if ((item->ide != RT_CAN_STDID) && (xid_idx < psNuCANFD->sCANFD_Config.sElemSize.u32XIDFC))
                {
                    nu_canfd_write_filter_item(psNuCANFD, item, &sid_idx, &xid_idx);
                }
            }
        }
    }

    nu_canfd_apply_gfc(psNuCANFD,
                       (sid_idx > 0U) ? RT_TRUE : RT_FALSE,
                       (xid_idx > 0U) ? RT_TRUE : RT_FALSE,
                       (psNuCANFD->sid_rmt_mask != 0U) ? RT_TRUE : RT_FALSE,
                       (psNuCANFD->xid_rmt_mask != 0U) ? RT_TRUE : RT_FALSE);
}
#endif

#if defined(RT_CAN_USING_CANFD)
static rt_err_t nu_canfd_validate_bit_timing(const struct rt_can_bit_timing *nt,
                                             const struct rt_can_bit_timing *dt,
                                             rt_bool_t check_data)
{
    if ((nt->prescaler < 1U) || (nt->prescaler > 512U) ||
        (nt->num_seg1 < 1U) || (nt->num_seg1 > 256U) ||
        (nt->num_seg2 < 1U) || (nt->num_seg2 > 128U) ||
        (nt->num_sjw < 1U) || (nt->num_sjw > 128U))
    {
        return -RT_EINVAL;
    }

    if (check_data && (dt != RT_NULL) && (dt->prescaler != 0U))
    {
        if ((dt->prescaler > 32U) ||
            (dt->num_seg1 < 1U) || (dt->num_seg1 > 32U) ||
            (dt->num_seg2 < 1U) || (dt->num_seg2 > 16U) ||
            (dt->num_sjw < 1U) || (dt->num_sjw > 16U) ||
            (dt->num_sspoff > 127U))
        {
            return -RT_EINVAL;
        }
    }

    return RT_EOK;
}

static void nu_canfd_apply_custom_bit_timing(nu_canfd_t psNuCANFD, const struct can_configure *cfg)
{
    CANFD_T *base = psNuCANFD->base;
    const struct rt_can_bit_timing *nt = &cfg->can_timing;

    base->NBTP = (((rt_uint32_t)nt->num_sjw - 1U) << CANFD_NBTP_NSJW_Pos) |
                 (((rt_uint32_t)nt->prescaler - 1U) << CANFD_NBTP_NBRP_Pos) |
                 (((rt_uint32_t)nt->num_seg1 - 1U) << CANFD_NBTP_NTSEG1_Pos) |
                 (((rt_uint32_t)nt->num_seg2 - 1U) << CANFD_NBTP_NTSEG2_Pos);

    if ((cfg->enable_canfd != 0U) && (cfg->canfd_timing.prescaler != 0U))
    {
        const struct rt_can_bit_timing *dt = &cfg->canfd_timing;
        rt_uint32_t dbtp = (((rt_uint32_t)dt->prescaler - 1U) << CANFD_DBTP_DBRP_Pos) |
                           (((rt_uint32_t)dt->num_seg1 - 1U) << CANFD_DBTP_DTSEG1_Pos) |
                           (((rt_uint32_t)dt->num_seg2 - 1U) << CANFD_DBTP_DTSEG2_Pos) |
                           (((rt_uint32_t)dt->num_sjw - 1U) << CANFD_DBTP_DSJW_Pos);

        if (dt->num_sspoff > 0U)
        {
            dbtp |= CANFD_DBTP_TDC_Msk;
            base->TDCR = (base->TDCR & ~CANFD_TDCR_TDCO_Msk) |
                         (((rt_uint32_t)dt->num_sspoff << CANFD_TDCR_TDCO_Pos) & CANFD_TDCR_TDCO_Msk);
        }
        base->DBTP = dbtp;
    }
}
#endif

static rt_err_t nu_canfd_configure(struct rt_can_device *can, struct can_configure *cfg)
{
    nu_canfd_t psNuCANFD = (nu_canfd_t)can;
    CANFD_FD_T *psCANFDConf = &psNuCANFD->sCANFD_Config;
    CANFD_ELEM_SIZE_T *psCANFDElemSize = &psCANFDConf->sElemSize;
    CANFD_T *base = psNuCANFD->base;
    rt_uint32_t u32UsedRamSize;
    rt_uint32_t tx_buf_cnt;

    RT_ASSERT(can);
    RT_ASSERT(cfg);

#if defined(RT_CAN_USING_CANFD)
    if (cfg->use_bit_timing != 0U)
    {
        rt_err_t bt_ret = nu_canfd_validate_bit_timing(&cfg->can_timing,
                                                       &cfg->canfd_timing,
                                                       (cfg->enable_canfd != 0U) ? RT_TRUE : RT_FALSE);
        if (bt_ret != RT_EOK)
        {
            return bt_ret;
        }
    }
#endif

    rt_memset(psCANFDConf, 0, sizeof(CANFD_FD_T));

    tx_buf_cnt = cfg->sndboxnumber + 1U;
    if (tx_buf_cnt < NU_CANFD_MIN_TX_BUF_NUM)
    {
        tx_buf_cnt = NU_CANFD_MIN_TX_BUF_NUM;
    }
    if (tx_buf_cnt > CANFD_MAX_TX_BUF_ELEMS)
    {
        tx_buf_cnt = CANFD_MAX_TX_BUF_ELEMS;
    }

    psCANFDElemSize->u32SIDFC = NU_CANFD_SID_FILTER_NUM;
    psCANFDElemSize->u32XIDFC = NU_CANFD_XID_FILTER_NUM;
    psCANFDElemSize->u32TxBuf = tx_buf_cnt;
    psCANFDElemSize->u32RxFifo0 = NU_CANFD_RX_FIFO0_NUM;
    psCANFDElemSize->u32UserDef = 1U;

#if defined(RT_CAN_USING_CANFD)
    u32UsedRamSize = CANFD_GetDefaultConfig(psCANFDConf,
                                            (cfg->enable_canfd != 0U) ? CANFD_OP_CAN_FD_MODE : CANFD_OP_CAN_MODE);
#else
    u32UsedRamSize = CANFD_GetDefaultConfig(psCANFDConf, CANFD_OP_CAN_MODE);
#endif

    LOG_D("Message RAM: %u @%08x, Used: %u B (SID:%u XID:%u RF0:%u TXB:%u)",
          psCANFDConf->u32MRamSize,
          (unsigned int)(rt_ubase_t)CANFD_SRAM_BASE_ADDR(base),
          u32UsedRamSize,
          psCANFDElemSize->u32SIDFC,
          psCANFDElemSize->u32XIDFC,
          psCANFDElemSize->u32RxFifo0,
          psCANFDElemSize->u32TxBuf);

    if (u32UsedRamSize > psCANFDConf->u32MRamSize)
    {
        LOG_E("Message RAM overflow: used %u > %u", u32UsedRamSize, psCANFDConf->u32MRamSize);
        return -RT_ENOMEM;
    }

    psCANFDConf->sBtConfig.sNormBitRate.u32BitRate = (cfg->baud_rate > 0U) ? cfg->baud_rate : CAN1MBaud;
#if defined(RT_CAN_USING_CANFD)
    if (cfg->enable_canfd != 0U)
    {
        psCANFDConf->sBtConfig.sDataBitRate.u32BitRate = (cfg->baud_rate_fd > 0U)
                                                             ? cfg->baud_rate_fd
                                                             : psCANFDConf->sBtConfig.sNormBitRate.u32BitRate;
    }
    else
    {
        psCANFDConf->sBtConfig.sDataBitRate.u32BitRate = 0U;
    }
#else
    psCANFDConf->sBtConfig.sDataBitRate.u32BitRate = 0U;
#endif

    switch (cfg->mode)
    {
    case RT_CAN_MODE_NORMAL:
        psCANFDConf->sBtConfig.evTestMode = eCANFD_NORMAL;
        break;

    case RT_CAN_MODE_LISTEN:
        psCANFDConf->sBtConfig.evTestMode = eCANFD_BUS_MONITOR;
        break;

    case RT_CAN_MODE_LOOPBACK:
    case RT_CAN_MODE_LOOPBACKANLISTEN:
        psCANFDConf->sBtConfig.evTestMode = eCANFD_LOOPBACK_INTERNAL;
        break;

    default:
        LOG_W("Unsupported operating mode: %u", cfg->mode);
        return -RT_ERROR;
    }

    psNuCANFD->tx_pending_mask = 0U;

    CANFD_Open(base, psCANFDConf);

#if defined(RT_CAN_USING_CANFD)
    if (cfg->use_bit_timing != 0U)
    {
        nu_canfd_apply_custom_bit_timing(psNuCANFD, cfg);
    }
#endif

#if defined(RT_CAN_USING_HDR)
    nu_canfd_restore_hdr_filters(psNuCANFD);
#else
    CANFD_SetGFC(base, eCANFD_ACC_NON_MATCH_FRM_RX_FIFO0, eCANFD_ACC_NON_MATCH_FRM_RX_FIFO0, 0U, 0U);
#endif

    nu_canfd_ie(psNuCANFD);

    if (CANFD_RunToNormal(base, TRUE) != CANFD_OK)
    {
        return -RT_ETIMEOUT;
    }

    return RT_EOK;
}

static rt_err_t nu_canfd_reconfigure(struct rt_can_device *can, struct can_configure *new_cfg)
{
    nu_canfd_t psNuCANFD = (nu_canfd_t)can;
    rt_err_t ret = nu_canfd_configure(can, new_cfg);

    if (ret == RT_EOK)
    {
        can->config = *new_cfg;
        nu_canfd_kick_nb_tx(psNuCANFD);
    }

    return ret;
}

#if defined(RT_CAN_USING_HDR)
static rt_err_t nu_canfd_set_filter(nu_canfd_t psNuCANFD, struct rt_can_filter_config *filter_cfg)
{
    CANFD_T *base = psNuCANFD->base;
    struct rt_can_device *can = &psNuCANFD->dev;
    rt_int32_t max_hdr = (rt_int32_t)can->config.maxhdr;
    rt_uint32_t used_hdr_mask = 0U;
    rt_uint32_t sid_cnt = 0U;
    rt_uint32_t xid_cnt = 0U;
    rt_uint32_t sid_idx = 0U;
    rt_uint32_t xid_idx = 0U;
    rt_bool_t was_running;
    rt_uint32_t i;
    rt_base_t level;

    if ((filter_cfg == RT_NULL) || ((filter_cfg->count > 0U) && (filter_cfg->items == RT_NULL)))
    {
        return -RT_EINVAL;
    }

    if (max_hdr > (rt_int32_t)NU_CANFD_MAX_HDR_NUM)
    {
        max_hdr = (rt_int32_t)NU_CANFD_MAX_HDR_NUM;
    }

    if (filter_cfg->actived == 0U)
    {
        rt_bool_t has_std = RT_FALSE;
        rt_bool_t has_ext = RT_FALSE;

        level = rt_spin_lock_irqsave(&psNuCANFD->lock);
        was_running = ((base->CCCR & CANFD_CCCR_INIT_Msk) == 0U) ? RT_TRUE : RT_FALSE;
        if (was_running && (CANFD_RunToNormal(base, FALSE) != CANFD_OK))
        {
            rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
            return -RT_ETIMEOUT;
        }
        base->CCCR |= CANFD_CCCR_CCE_Msk;

        if (filter_cfg->count == 0U)
        {
            nu_canfd_clear_hw_filters(psNuCANFD);
            if (can->hdr != RT_NULL)
            {
                for (i = 0U; i < can->config.maxhdr; i++)
                {
                    nu_canfd_detach_hdr_slot(&can->hdr[i], RT_TRUE);
                    rt_memset(&can->hdr[i].filter, 0, sizeof(struct rt_can_filter_item));
                }
            }
        }
        else
        {
            CANFD_SID_FILTER_T sStdDis = { 0 };
            CANFD_XID_FILTER_T sXidDis = { 0 };

            sStdDis.SFEC = eCANFD_FLTR_ELEM_DIS;
            sXidDis.EFEC = eCANFD_FLTR_ELEM_DIS;

            for (i = 0U; i < filter_cfg->count; i++)
            {
                rt_int32_t hdr_bank = filter_cfg->items[i].hdr_bank;
                rt_uint32_t idx;

                if ((hdr_bank < 0) || (hdr_bank >= max_hdr))
                {
                    continue;
                }

                if ((can->hdr != RT_NULL) && ((rt_uint32_t)hdr_bank < can->config.maxhdr))
                {
                    nu_canfd_detach_hdr_slot(&can->hdr[hdr_bank], RT_FALSE);
                }

                for (idx = 0U; idx < NU_CANFD_SID_FILTER_NUM; idx++)
                {
                    if (psNuCANFD->sid_hdr_map[idx] == hdr_bank)
                    {
                        psNuCANFD->sid_hdr_map[idx] = -1;
                        psNuCANFD->sid_rmt_mask &= ~(1UL << idx);
                        CANFD_Transfer(base, eCANFD_MSG_SID, &sStdDis, idx);
                    }
                }
                for (idx = 0U; idx < NU_CANFD_XID_FILTER_NUM; idx++)
                {
                    if (psNuCANFD->xid_hdr_map[idx] == hdr_bank)
                    {
                        psNuCANFD->xid_hdr_map[idx] = -1;
                        psNuCANFD->xid_rmt_mask &= ~(1UL << idx);
                        CANFD_Transfer(base, eCANFD_MSG_XID, &sXidDis, idx);
                    }
                }
            }

            for (i = 0U; i < NU_CANFD_SID_FILTER_NUM; i++)
            {
                if (psNuCANFD->sid_hdr_map[i] >= 0)
                {
                    has_std = RT_TRUE;
                }
            }
            for (i = 0U; i < NU_CANFD_XID_FILTER_NUM; i++)
            {
                if (psNuCANFD->xid_hdr_map[i] >= 0)
                {
                    has_ext = RT_TRUE;
                }
            }
        }

        nu_canfd_apply_gfc(psNuCANFD,
                           has_std,
                           has_ext,
                           (psNuCANFD->sid_rmt_mask != 0U) ? RT_TRUE : RT_FALSE,
                           (psNuCANFD->xid_rmt_mask != 0U) ? RT_TRUE : RT_FALSE);

        if (was_running && (CANFD_RunToNormal(base, TRUE) != CANFD_OK))
        {
            rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
            return -RT_ETIMEOUT;
        }
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

        return RT_EOK;
    }

    for (i = 0U; i < filter_cfg->count; i++)
    {
        rt_int32_t hdr_bank = filter_cfg->items[i].hdr_bank;

        if ((hdr_bank < -1) || (hdr_bank >= max_hdr))
        {
            return -RT_EINVAL;
        }
        if (hdr_bank >= 0)
        {
            if ((used_hdr_mask & (1UL << (rt_uint32_t)hdr_bank)) != 0U)
            {
                return -RT_EINVAL;
            }
            used_hdr_mask |= (1UL << (rt_uint32_t)hdr_bank);
        }

        if (filter_cfg->items[i].ide == RT_CAN_STDID)
        {
            sid_cnt++;
        }
        else
        {
            xid_cnt++;
        }
    }

    if ((sid_cnt > psNuCANFD->sCANFD_Config.sElemSize.u32SIDFC) ||
        (xid_cnt > psNuCANFD->sCANFD_Config.sElemSize.u32XIDFC))
    {
        return -RT_EINVAL;
    }

    for (i = 0U; i < filter_cfg->count; i++)
    {
        if (filter_cfg->items[i].hdr_bank < 0)
        {
            rt_int32_t cand;
            rt_int32_t assigned = -1;
            for (cand = 0; cand < max_hdr; cand++)
            {
                if ((used_hdr_mask & (1UL << (rt_uint32_t)cand)) == 0U)
                {
                    assigned = cand;
                    used_hdr_mask |= (1UL << (rt_uint32_t)cand);
                    break;
                }
            }
            if (assigned < 0)
            {
                return -RT_EINVAL;
            }
            filter_cfg->items[i].hdr_bank = assigned;
        }
    }

    level = rt_spin_lock_irqsave(&psNuCANFD->lock);
    was_running = ((base->CCCR & CANFD_CCCR_INIT_Msk) == 0U) ? RT_TRUE : RT_FALSE;
    if (was_running && (CANFD_RunToNormal(base, FALSE) != CANFD_OK))
    {
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
        return -RT_ETIMEOUT;
    }
    base->CCCR |= CANFD_CCCR_CCE_Msk;

    nu_canfd_clear_hw_filters(psNuCANFD);
    if (can->hdr != RT_NULL)
    {
        for (i = 0U; i < can->config.maxhdr; i++)
        {
            nu_canfd_detach_hdr_slot(&can->hdr[i], RT_TRUE);
        }
    }

    for (i = 0U; i < filter_cfg->count; i++)
    {
        nu_canfd_write_filter_item(psNuCANFD, &filter_cfg->items[i], &sid_idx, &xid_idx);
    }

    nu_canfd_apply_gfc(psNuCANFD,
                       (sid_idx > 0U) ? RT_TRUE : RT_FALSE,
                       (xid_idx > 0U) ? RT_TRUE : RT_FALSE,
                       (psNuCANFD->sid_rmt_mask != 0U) ? RT_TRUE : RT_FALSE,
                       (psNuCANFD->xid_rmt_mask != 0U) ? RT_TRUE : RT_FALSE);

    if (was_running && (CANFD_RunToNormal(base, TRUE) != CANFD_OK))
    {
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
        return -RT_ETIMEOUT;
    }
    rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

    return RT_EOK;
}
#endif

static void nu_canfd_get_status(struct rt_can_device *can, nu_canfd_t psNuCANFD, void *arg)
{
    CANFD_T *base = psNuCANFD->base;
    rt_uint8_t tx_err = 0U;
    rt_uint8_t rx_err = 0U;
    rt_uint32_t u32ProtocolStatus = base->PSR;
    rt_uint32_t lec;

    RT_ASSERT(arg);

    CANFD_GetBusErrCount(base, &tx_err, &rx_err);
    can->status.rcverrcnt = rx_err;
    can->status.snderrcnt = tx_err;

    lec = (u32ProtocolStatus & CANFD_PSR_LEC_Msk) >> CANFD_PSR_LEC_Pos;
    if (lec <= RT_CAN_BUS_CRC_ERR)
    {
        can->status.lasterrtype = lec;
    }

    if ((u32ProtocolStatus & CANFD_PSR_BO_Msk) != 0U)
    {
        can->status.errcode = BUSOFF;
    }
    else if ((u32ProtocolStatus & CANFD_PSR_EP_Msk) != 0U)
    {
        can->status.errcode = ERRPASSIVE;
    }
    else if ((u32ProtocolStatus & CANFD_PSR_EW_Msk) != 0U)
    {
        can->status.errcode = ERRWARNING;
    }
    else
    {
        can->status.errcode = NORMAL;
    }

    rt_memcpy(arg, &can->status, sizeof(struct rt_can_status));
}

static rt_err_t nu_canfd_control(struct rt_can_device *can, int cmd, void *arg)
{
    rt_uint32_t argval = (rt_uint32_t)(rt_ubase_t)arg;
    nu_canfd_t psNuCANFD = (nu_canfd_t)can;

    RT_ASSERT(can);

    switch (cmd)
    {
    case RT_DEVICE_CTRL_SET_INT:
    {
        CANFD_T *base = psNuCANFD->base;
        rt_base_t level = rt_spin_lock_irqsave(&psNuCANFD->lock);
        if ((argval & RT_DEVICE_FLAG_INT_TX) != 0U)
        {
            psNuCANFD->tx_pending_mask &= base->TXBRP;
        }
        psNuCANFD->int_flag |= argval;
        nu_canfd_ie(psNuCANFD);
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

        if (((argval & (RT_DEVICE_FLAG_INT_RX | RT_DEVICE_FLAG_INT_TX)) != 0U) &&
            ((base->CCCR & CANFD_CCCR_INIT_Msk) != 0U))
        {
            if (CANFD_RunToNormal(base, TRUE) != CANFD_OK)
            {
                return -RT_ETIMEOUT;
            }
        }
        if ((argval & RT_DEVICE_FLAG_INT_TX) != 0U)
        {
            nu_canfd_kick_nb_tx(psNuCANFD);
        }
        break;
    }
    case RT_DEVICE_CTRL_CLR_INT:
    {
        CANFD_T *base = psNuCANFD->base;
        rt_base_t level = rt_spin_lock_irqsave(&psNuCANFD->lock);
        psNuCANFD->int_flag &= ~argval;
        nu_canfd_ie(psNuCANFD);
        if ((argval & RT_DEVICE_FLAG_INT_TX) != 0U)
        {
            rt_uint32_t tx_buf_cnt = psNuCANFD->sCANFD_Config.sElemSize.u32TxBuf;
            rt_uint32_t start_box = (can->config.sndboxnumber < tx_buf_cnt) ? can->config.sndboxnumber : 0U;
            rt_uint32_t nb_mask = ((tx_buf_cnt >= 32U) ? 0xFFFFFFFFUL : ((1UL << tx_buf_cnt) - 1UL)) &
                                  (~((1UL << start_box) - 1UL));
            rt_uint32_t active_nb = nb_mask & base->TXBRP;

            if (active_nb != 0U)
            {
                base->TXBCR = active_nb;
            }
            psNuCANFD->tx_pending_mask &= ~nb_mask;
            if (can->nb_tx_rb.buffer_ptr != RT_NULL)
            {
                rt_size_t queued_bytes = rt_ringbuffer_data_len(&can->nb_tx_rb);
                can->status.dropedsndpkg += (rt_uint32_t)(queued_bytes / sizeof(struct rt_can_msg));
                rt_ringbuffer_reset(&can->nb_tx_rb);
            }
        }
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
        break;
    }

#if defined(RT_CAN_USING_HDR)
    case RT_CAN_CMD_SET_FILTER:
        return nu_canfd_set_filter(psNuCANFD, (struct rt_can_filter_config *)arg);
#endif

    case RT_CAN_CMD_SET_MODE:
        if ((argval != RT_CAN_MODE_NORMAL) &&
            (argval != RT_CAN_MODE_LISTEN) &&
            (argval != RT_CAN_MODE_LOOPBACK) &&
            (argval != RT_CAN_MODE_LOOPBACKANLISTEN))
        {
            return -RT_ERROR;
        }
        if (argval != can->config.mode)
        {
            struct can_configure tmp_cfg = can->config;
            tmp_cfg.mode = argval;
            return nu_canfd_reconfigure(can, &tmp_cfg);
        }
        break;

    case RT_CAN_CMD_SET_BAUD:
        if ((argval == 0U) || (argval > CAN1MBaud))
        {
            return -RT_EINVAL;
        }
        if ((argval != can->config.baud_rate)
#if defined(RT_CAN_USING_CANFD)
            || (can->config.use_bit_timing != 0U)
#endif
        )
        {
            struct can_configure tmp_cfg = can->config;
            tmp_cfg.baud_rate = argval;
#if defined(RT_CAN_USING_CANFD)
            tmp_cfg.use_bit_timing = 0U;
#endif
            return nu_canfd_reconfigure(can, &tmp_cfg);
        }
        break;

    case RT_CAN_CMD_SET_PRIV:
        if ((argval != RT_CAN_MODE_PRIV) && (argval != RT_CAN_MODE_NOPRIV))
        {
            return -RT_EINVAL;
        }
        can->config.privmode = argval;
        break;

    case RT_CAN_CMD_START:
    {
        CANFD_T *base = psNuCANFD->base;

        if (argval != 0U)
        {
            if (CANFD_RunToNormal(base, TRUE) != CANFD_OK)
            {
                return -RT_ETIMEOUT;
            }
        }
        else
        {
            rt_base_t level = rt_spin_lock_irqsave(&psNuCANFD->lock);
            if (base->TXBRP != 0U)
            {
                base->TXBCR = base->TXBRP;
            }
            psNuCANFD->tx_pending_mask = 0U;
            rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

            if (CANFD_RunToNormal(base, FALSE) != CANFD_OK)
            {
                return -RT_ETIMEOUT;
            }
#if defined(RT_CAN_USING_HDR)
            if (can->hdr == RT_NULL)
            {
                base->CCCR |= CANFD_CCCR_CCE_Msk;
                nu_canfd_clear_hw_filters(psNuCANFD);
                nu_canfd_apply_gfc(psNuCANFD, RT_FALSE, RT_FALSE, RT_FALSE, RT_FALSE);
            }
#endif
            CANFD_ClearStatusFlag(base, 0xFFFFFFFFUL);
        }
        break;
    }

    case RT_CAN_CMD_GET_STATUS:
        nu_canfd_get_status(can, psNuCANFD, arg);
        break;

#if defined(RT_CAN_USING_CANFD)
    case RT_CAN_CMD_SET_CANFD:
    {
        rt_uint32_t enable = (argval != 0U) ? 1U : 0U;
        if (enable != can->config.enable_canfd)
        {
            struct can_configure tmp_cfg = can->config;
            tmp_cfg.enable_canfd = enable;
            return nu_canfd_reconfigure(can, &tmp_cfg);
        }
        break;
    }
    case RT_CAN_CMD_SET_BAUD_FD:
        if (argval == 0U)
        {
            return -RT_EINVAL;
        }
        if ((argval != can->config.baud_rate_fd) || (can->config.use_bit_timing != 0U))
        {
            struct can_configure tmp_cfg = can->config;
            tmp_cfg.baud_rate_fd = argval;
            tmp_cfg.use_bit_timing = 0U;
            if (tmp_cfg.enable_canfd != 0U)
            {
                return nu_canfd_reconfigure(can, &tmp_cfg);
            }
            can->config = tmp_cfg;
        }
        break;

    case RT_CAN_CMD_SET_BITTIMING:
    {
        struct rt_can_bit_timing_config *timing_configs = (struct rt_can_bit_timing_config *)arg;
        struct can_configure tmp_cfg;

        if ((timing_configs == RT_NULL) || (timing_configs->items == RT_NULL) ||
            (timing_configs->count < 1U) || (timing_configs->count > 2U))
        {
            return -RT_EINVAL;
        }

        tmp_cfg = can->config;
        tmp_cfg.use_bit_timing = 1U;
        tmp_cfg.can_timing = timing_configs->items[0];
        if (timing_configs->count == 2U)
        {
            tmp_cfg.canfd_timing = timing_configs->items[1];
        }
        else
        {
            rt_memset(&tmp_cfg.canfd_timing, 0, sizeof(tmp_cfg.canfd_timing));
        }

        return nu_canfd_reconfigure(can, &tmp_cfg);
    }
#endif

    default:
        return -RT_EINVAL;
    }

    return RT_EOK;
}

static rt_err_t nu_canfd_prepare_tx_buf(const struct rt_can_device *can, const struct rt_can_msg *pmsg, CANFD_TX_BUF_T *psTxMsg)
{
    rt_uint32_t data_bytes;

    rt_memset(psTxMsg, 0, (rt_size_t)((rt_uint8_t *)psTxMsg->DB - (rt_uint8_t *)psTxMsg));

    psTxMsg->XTD = pmsg->ide;
    if (psTxMsg->XTD != 0U)
    {
        psTxMsg->ID = pmsg->id & RT_CAN_EXT_ID_MASK;
    }
    else
    {
        psTxMsg->ID = CANFD_SET_SID(pmsg->id & RT_CAN_STD_ID_MASK);
    }

    psTxMsg->RTR = pmsg->rtr;

#if defined(RT_CAN_USING_CANFD)
    if ((pmsg->fd_frame != 0U) && (can->config.enable_canfd == 0U))
    {
        return -RT_EINVAL;
    }
    if ((pmsg->fd_frame == 0U) && (pmsg->brs != 0U))
    {
        return -RT_EINVAL;
    }
    if ((pmsg->fd_frame != 0U) && (psTxMsg->RTR != 0U))
    {
        return -RT_EINVAL;
    }
    psTxMsg->FDF = (pmsg->fd_frame != 0U) ? 1U : 0U;
    psTxMsg->BRS = ((pmsg->fd_frame != 0U) && (pmsg->brs != 0U)) ? 1U : 0U;
    if (pmsg->len > ((psTxMsg->FDF != 0U) ? CAN_MSG_64BYTES : CAN_MSG_8BYTES))
    {
        return -RT_EINVAL;
    }
#else
    RT_UNUSED(can);
    psTxMsg->FDF = 0U;
    psTxMsg->BRS = 0U;
    if (pmsg->len > CAN_MSG_8BYTES)
    {
        return -RT_EINVAL;
    }
#endif

    psTxMsg->DLC = pmsg->len;
    data_bytes = CANFD_DecodeDLC(psTxMsg->DLC);
    if ((data_bytes > sizeof(pmsg->data)) || (data_bytes > sizeof(psTxMsg->DB)))
    {
        return -RT_EINVAL;
    }

    if ((psTxMsg->RTR == 0U) && (data_bytes > 0U))
    {
        rt_uint32_t tail_rem = data_bytes & 3U;
        rt_memcpy(&psTxMsg->DB[0], &pmsg->data[0], data_bytes);
        if (tail_rem != 0U)
        {
            rt_memset(&psTxMsg->DB[data_bytes], 0, 4U - tail_rem);
        }
    }

    return RT_EOK;
}

static rt_ssize_t nu_canfd_sendmsg(struct rt_can_device *can, const void *buf, rt_uint32_t boxno)
{
    CANFD_TX_BUF_T sTxMsg;
    const struct rt_can_msg *pmsg = (const struct rt_can_msg *)buf;
    nu_canfd_t psNuCANFD = (nu_canfd_t)can;
    CANFD_T *base;
    rt_err_t prep_ret;
    rt_base_t level;

    RT_ASSERT(can);
    RT_ASSERT(buf);

    if (boxno >= psNuCANFD->sCANFD_Config.sElemSize.u32TxBuf)
    {
        return -RT_EINVAL;
    }

    prep_ret = nu_canfd_prepare_tx_buf(can, pmsg, &sTxMsg);
    if (prep_ret != RT_EOK)
    {
        return prep_ret;
    }

    base = psNuCANFD->base;

    level = rt_spin_lock_irqsave(&psNuCANFD->lock);
    if ((base->TXBRP & (1UL << boxno)) != 0U)
    {
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
        return -RT_EBUSY;
    }
    psNuCANFD->tx_pending_mask |= (1UL << boxno);
    if (CANFD_Transfer(base, eCANFD_MSG_DTB, &sTxMsg, boxno) == RT_NULL)
    {
        psNuCANFD->tx_pending_mask &= ~(1UL << boxno);
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
        return -RT_ERROR;
    }
    rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

    return RT_EOK;
}

static rt_ssize_t nu_canfd_sendmsg_nonblocking(struct rt_can_device *can, const void *buf)
{
    CANFD_TX_BUF_T sTxMsg;
    const struct rt_can_msg *pmsg = (const struct rt_can_msg *)buf;
    nu_canfd_t psNuCANFD = (nu_canfd_t)can;
    CANFD_T *base;
    rt_uint32_t tx_buf_cnt;
    rt_uint32_t start_box;
    rt_uint32_t avail_mask;
    rt_uint32_t valid_mask;
    rt_err_t prep_ret;
    rt_base_t level;

    RT_ASSERT(can);
    RT_ASSERT(buf);

    if (((can->parent.open_flag & RT_DEVICE_FLAG_INT_TX) == 0U) ||
        ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_TX) == 0U))
    {
        return -RT_ENOSYS;
    }

    prep_ret = nu_canfd_prepare_tx_buf(can, pmsg, &sTxMsg);
    if (prep_ret != RT_EOK)
    {
        return prep_ret;
    }

    base = psNuCANFD->base;
    tx_buf_cnt = psNuCANFD->sCANFD_Config.sElemSize.u32TxBuf;
    start_box = (can->config.sndboxnumber < tx_buf_cnt) ? can->config.sndboxnumber : 0U;
    valid_mask = ((tx_buf_cnt >= 32U) ? 0xFFFFFFFFUL : ((1UL << tx_buf_cnt) - 1UL)) & (~((1UL << start_box) - 1UL));

    level = rt_spin_lock_irqsave(&psNuCANFD->lock);
    if (((can->parent.open_flag & RT_DEVICE_FLAG_INT_TX) == 0U) ||
        ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_TX) == 0U))
    {
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
        return -RT_ENOSYS;
    }
    avail_mask = valid_mask & (~(psNuCANFD->tx_pending_mask | base->TXBRP));
    if (avail_mask != 0U)
    {
        rt_uint32_t boxno = (rt_uint32_t)nu_ctz(avail_mask);
        psNuCANFD->tx_pending_mask |= (1UL << boxno);
        if (CANFD_Transfer(base, eCANFD_MSG_DTB, &sTxMsg, boxno) == RT_NULL)
        {
            psNuCANFD->tx_pending_mask &= ~(1UL << boxno);
            rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
            return -RT_ERROR;
        }
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
        return RT_EOK;
    }
    rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

    return -RT_EBUSY;
}

static void nu_canfd_kick_nb_tx(nu_canfd_t psNuCANFD)
{
    struct rt_can_device *can = &psNuCANFD->dev;
    CANFD_T *base = psNuCANFD->base;
    rt_base_t level;

    if (can->nb_tx_rb.buffer_ptr == RT_NULL)
    {
        return;
    }

    level = rt_spin_lock_irqsave(&psNuCANFD->lock);
    psNuCANFD->tx_pending_mask &= base->TXBRP;
    rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

    while (((can->parent.open_flag & RT_DEVICE_FLAG_INT_TX) != 0U) &&
           ((psNuCANFD->int_flag & RT_DEVICE_FLAG_INT_TX) != 0U))
    {
        struct rt_can_msg msg_to_send;
        rt_bool_t has_msg = RT_FALSE;
        rt_ssize_t ret;

        level = rt_spin_lock_irqsave(&psNuCANFD->lock);
        if (rt_ringbuffer_data_len(&can->nb_tx_rb) >= sizeof(struct rt_can_msg))
        {
            rt_ringbuffer_get(&can->nb_tx_rb, (rt_uint8_t *)&msg_to_send, sizeof(struct rt_can_msg));
            has_msg = RT_TRUE;
        }
        rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);

        if (!has_msg)
        {
            break;
        }

        ret = nu_canfd_sendmsg_nonblocking(can, &msg_to_send);
        if (ret == -RT_EBUSY)
        {
            level = rt_spin_lock_irqsave(&psNuCANFD->lock);
            rt_ringbuffer_put_force(&can->nb_tx_rb, (rt_uint8_t *)&msg_to_send, sizeof(struct rt_can_msg));
            rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
            break;
        }
        else if (ret != RT_EOK)
        {
            level = rt_spin_lock_irqsave(&psNuCANFD->lock);
            can->status.dropedsndpkg++;
            rt_spin_unlock_irqrestore(&psNuCANFD->lock, level);
        }
    }
}

static rt_ssize_t nu_canfd_recvmsg(struct rt_can_device *can, void *buf, rt_uint32_t boxno)
{
    CANFD_RX_BUF_T sRxMsg;
    struct rt_can_msg *pmsg;
    nu_canfd_t psNuCANFD = (nu_canfd_t)can;
    rt_uint32_t data_bytes;

    RT_ASSERT(can);
    RT_ASSERT(buf);
    RT_UNUSED(boxno);

    if (CANFD_Transfer(psNuCANFD->base, eCANFD_MSG_RF0, &sRxMsg, 0U) == RT_NULL)
    {
        return -1;
    }

    pmsg = (struct rt_can_msg *)buf;
    rt_memset(pmsg, 0, (rt_size_t)((rt_uint8_t *)pmsg->data - (rt_uint8_t *)pmsg));
    pmsg->rxfifo = CAN_RX_FIFO0;

#if defined(RT_CAN_USING_HDR)
    {
        rt_int32_t hdr_idx = -1;
        if (sRxMsg.ANMF == 0U)
        {
            if (sRxMsg.XTD == 0U)
            {
                if (sRxMsg.FIDX < NU_CANFD_SID_FILTER_NUM)
                {
                    if ((sRxMsg.RTR != 0U) && ((psNuCANFD->sid_rmt_mask & (1UL << sRxMsg.FIDX)) == 0U))
                    {
                        return -1;
                    }
                    hdr_idx = psNuCANFD->sid_hdr_map[sRxMsg.FIDX];
                }
            }
            else
            {
                if (sRxMsg.FIDX < NU_CANFD_XID_FILTER_NUM)
                {
                    if ((sRxMsg.RTR != 0U) && ((psNuCANFD->xid_rmt_mask & (1UL << sRxMsg.FIDX)) == 0U))
                    {
                        return -1;
                    }
                    hdr_idx = psNuCANFD->xid_hdr_map[sRxMsg.FIDX];
                }
            }
        }
        if ((hdr_idx < 0) || (hdr_idx >= (rt_int32_t)can->config.maxhdr))
        {
            hdr_idx = 0;
        }
        pmsg->hdr_index = hdr_idx;
    }
#else
    pmsg->hdr_index = -1;
#endif

    pmsg->ide = (sRxMsg.XTD != 0U) ? RT_CAN_EXTID : RT_CAN_STDID;
    if (pmsg->ide == RT_CAN_EXTID)
    {
        pmsg->id = sRxMsg.ID;
    }
    else
    {
        pmsg->id = CANFD_GET_SID(sRxMsg.ID);
    }

    pmsg->rtr = (sRxMsg.RTR != 0U) ? RT_CAN_RTR : RT_CAN_DTR;
#if defined(RT_CAN_USING_CANFD)
    pmsg->fd_frame = (sRxMsg.FDF != 0U) ? 1U : 0U;
    pmsg->brs = (sRxMsg.BRS != 0U) ? 1U : 0U;
#endif

    pmsg->len = sRxMsg.DLC;
    data_bytes = CANFD_DecodeDLC(sRxMsg.DLC);
    if ((sRxMsg.FDF == 0U) && (data_bytes > 8U))
    {
        data_bytes = 8U;
    }
    if (data_bytes > sizeof(pmsg->data))
    {
        data_bytes = sizeof(pmsg->data);
    }

    if ((pmsg->rtr == RT_CAN_DTR) && (data_bytes > 0U))
    {
        rt_memcpy(&pmsg->data[0], &sRxMsg.DB[0], data_bytes);
    }

    return RT_EOK;
}

int rt_hw_canfd_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    for (i = (CANFD_START + 1); i < CANFD_CNT; i++)
    {
        rt_spin_lock_init(&nu_canfd_arr[i].lock);
        nu_canfd_arr[i].dev.config = nu_canfd_default_config;

#if defined(RT_CAN_USING_HDR)
        nu_canfd_arr[i].dev.config.maxhdr = (RT_CANMSG_BOX_SZ > NU_CANFD_MAX_HDR_NUM) ? NU_CANFD_MAX_HDR_NUM : RT_CANMSG_BOX_SZ;
#endif
        ret = rt_hw_can_register(&nu_canfd_arr[i].dev, nu_canfd_arr[i].name, &nu_canfd_ops, RT_NULL);
        RT_ASSERT(ret == RT_EOK);

        rt_hw_interrupt_install(nu_canfd_arr[i].irqn0, nu_canfd_isr, &nu_canfd_arr[i], nu_canfd_arr[i].name);
        rt_hw_interrupt_install(nu_canfd_arr[i].irqn1, nu_canfd_isr, &nu_canfd_arr[i], nu_canfd_arr[i].name);

        rt_hw_interrupt_mask(nu_canfd_arr[i].irqn0);
        rt_hw_interrupt_mask(nu_canfd_arr[i].irqn1);
    }

    return (int)ret;
}
INIT_DEVICE_EXPORT(rt_hw_canfd_init);

#endif /* defined(BSP_USING_CANFD) */
