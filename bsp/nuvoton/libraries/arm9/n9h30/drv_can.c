/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include <rtconfig.h>

#if defined(BSP_USING_CAN) && defined(RT_USING_CAN) && (defined(BSP_USING_CAN0) || defined(BSP_USING_CAN1))

#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.can"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define RX_MSG_ID_INDEX     (0U)
#define TX_MSG_ID_INDEX     ((rt_uint32_t)RT_CANMSG_BOX_SZ)
#define NU_CAN_MAX_MSG_OBJS (32U)
#define NU_CAN_LEC_UNUSED   (0x7UL)
#define IS_CAN_STDID(STDID) ((STDID) <= 0x7FFUL)
#define IS_CAN_EXTID(EXTID) ((EXTID) <= 0x1FFFFFFFUL)
#define IS_CAN_DLC(DLC)     ((DLC) <= 8U)

#define CAN_DISABLE_AUTO_RETRANSMISSION(can) ((can)->CON |= CAN_CON_DAR_Msk)
#define CAN_ENABLE_AUTO_RETRANSMISSION(can)  ((can)->CON &= ~CAN_CON_DAR_Msk)

/* Default config for can_configure structure */
#ifdef RT_CAN_USING_HDR
#define NU_CAN_CONFIG_DEFAULT                          \
    {                                                  \
        CAN1MBaud,          /* 1M bits/s       */      \
        64,                 /* message box max size */ \
        RT_CANSND_BOX_NUM,  /* message box number   */ \
        RT_CAN_MODE_NORMAL, /* Normal mode     */      \
        0,                  /* privmode        */      \
        0,                  /* reserved        */      \
        100,                /* Timeout Tick    */      \
        RT_CANMSG_BOX_SZ,   /* Max header number */    \
    }
#else
#define NU_CAN_CONFIG_DEFAULT                          \
    {                                                  \
        CAN1MBaud,          /* 1M bits/s       */      \
        64,                 /* message box max size */ \
        RT_CANSND_BOX_NUM,  /* message box number   */ \
        RT_CAN_MODE_NORMAL, /* Normal mode     */      \
        0,                  /* privmode        */      \
        0,                  /* reserved        */      \
        100,                /* Timeout Tick    */      \
    }
#endif

#define DEFINE_NU_CAN(_idx)         \
    {                               \
        .name = "can" #_idx,        \
        .base = CAN##_idx,          \
        .irqn = IRQ_CAN##_idx,      \
        .rstidx = CAN##_idx##RST,   \
        .clkidx = CAN##_idx##CKEN,  \
    }

/* Types / Structures ---------------------------------------------------------*/
enum
{
    CAN_START = -1,
#if defined(BSP_USING_CAN0)
    CAN0_IDX,
#endif
#if defined(BSP_USING_CAN1)
    CAN1_IDX,
#endif
    CAN_CNT,
};

#ifdef RT_CAN_USING_HDR
struct nu_can_rx_slot
{
    rt_bool_t active;
    struct rt_can_filter_item item;
};
#endif

struct nu_can
{
    struct rt_can_device dev;
    const char *name;
    CAN_T *base;
    IRQn_Type irqn;
    E_SYS_IPRST rstidx;
    E_SYS_IPCLK clkidx;
    rt_uint32_t int_flag;
#ifdef RT_CAN_USING_HDR
    rt_bool_t filter_active;
    struct nu_can_rx_slot rx_slots[RT_CANMSG_BOX_SZ];
#endif
};
typedef struct nu_can *nu_can_t;

/* Static Function Prototypes ------------------------------------------------*/
static rt_err_t nu_can_configure(struct rt_can_device *can, struct can_configure *cfg);
static rt_err_t nu_can_control(struct rt_can_device *can, int cmd, void *arg);
static rt_ssize_t nu_can_sendmsg(struct rt_can_device *can, const void *buf, rt_uint32_t boxno);
static rt_ssize_t nu_can_recvmsg(struct rt_can_device *can, void *buf, rt_uint32_t boxno);
static void nu_can_isr(int vector, void *param);

/* Static Variables ----------------------------------------------------------*/
static struct nu_can nu_can_arr[] = {
#if defined(BSP_USING_CAN0)
    DEFINE_NU_CAN(0),
#endif
#if defined(BSP_USING_CAN1)
    DEFINE_NU_CAN(1),
#endif
};

static const struct rt_can_ops nu_can_ops = {
    .configure = nu_can_configure,
    .control = nu_can_control,
    .sendmsg = nu_can_sendmsg,
    .recvmsg = nu_can_recvmsg,
};

static const struct can_configure nu_can_default_config = NU_CAN_CONFIG_DEFAULT;

/* Functions Implementation --------------------------------------------------*/
static void nu_can_ie(nu_can_t psNuCAN)
{
    rt_uint32_t u32CanIE = 0U;

    if ((psNuCAN->int_flag & (RT_DEVICE_FLAG_INT_RX | RT_DEVICE_FLAG_INT_TX)) != 0U)
    {
        u32CanIE |= CAN_CON_SIE_Msk;
    }

    if ((psNuCAN->int_flag & RT_DEVICE_CAN_INT_ERR) != 0U)
    {
        u32CanIE |= CAN_CON_EIE_Msk;
    }

    CAN_DisableInt(psNuCAN->base, CAN_CON_IE_Msk | CAN_CON_SIE_Msk | CAN_CON_EIE_Msk);
    if (u32CanIE != 0U)
    {
        CAN_EnableInt(psNuCAN->base, CAN_CON_IE_Msk | u32CanIE);
        rt_hw_interrupt_umask(psNuCAN->irqn);
    }
    else
    {
        rt_hw_interrupt_mask(psNuCAN->irqn);
    }
}

static void nu_can_busoff_recovery(CAN_T *can)
{
    uint32_t regCon = can->CON;
    uint32_t regTest = can->TEST;
    uint32_t saved_ie = regCon & (CAN_CON_IE_Msk | CAN_CON_SIE_Msk | CAN_CON_EIE_Msk);

    /* Release bus-off state by toggling INIT mode without blocking timer context */
    CAN_EnterInitMode(can, regCon & ~(CAN_CON_IE_Msk | CAN_CON_SIE_Msk | CAN_CON_EIE_Msk));

    if ((regCon & CAN_CON_TEST_Msk) != 0U)
    {
        CAN_EnterTestMode(can, regTest);
    }

    CAN_LeaveInitMode(can);
    if (saved_ie != 0U)
    {
        CAN_EnableInt(can, saved_ie);
    }
}

static rt_err_t nu_can_status_cb(struct rt_can_device *can, void *user_data)
{
    nu_can_t psNuCAN = (nu_can_t)can;
    uint32_t u32Status = CAN_GET_INT_STATUS(psNuCAN->base);

    RT_UNUSED(user_data);

    if ((u32Status & CAN_STATUS_BOFF_Msk) != 0U)
    {
        nu_can_busoff_recovery(psNuCAN->base);
    }

    return RT_EOK;
}

#ifdef RT_CAN_USING_HDR
static void nu_can_clear_rx_msgobjs(CAN_T *tCAN)
{
    rt_uint32_t i;

    for (i = RX_MSG_ID_INDEX; i < TX_MSG_ID_INDEX; i++)
    {
        CAN_InitialMsgObj(tCAN, (uint8_t)i);
    }
}

static void nu_can_purge_hdr_bank(struct rt_can_device *can, rt_uint32_t bank)
{
    struct rt_can_rx_fifo *rx_fifo = (struct rt_can_rx_fifo *)can->can_rx;
    rt_base_t level;

    if ((can->hdr == RT_NULL) || (bank >= can->config.maxhdr))
    {
        return;
    }

    level = rt_hw_interrupt_disable();
    if (rx_fifo != RT_NULL)
    {
        while (!rt_list_isempty(&can->hdr[bank].list))
        {
            struct rt_can_msg_list *listmsg;

            listmsg = rt_list_entry(can->hdr[bank].list.next, struct rt_can_msg_list, hdrlist);
            rt_list_remove(&listmsg->hdrlist);
            rt_list_remove(&listmsg->list);
            listmsg->owner = RT_NULL;
            if (can->hdr[bank].msgs > 0U)
            {
                can->hdr[bank].msgs--;
            }
            rt_list_insert_before(&rx_fifo->freelist, &listmsg->list);
            rx_fifo->freenumbers++;
        }
    }
    can->hdr[bank].connected = 0;
    can->hdr[bank].msgs = 0;
    rt_hw_interrupt_enable(level);
}

static rt_err_t nu_can_apply_hw_filters(nu_can_t psNuCAN)
{
    CAN_T *base = psNuCAN->base;
    rt_uint32_t i;

    nu_can_clear_rx_msgobjs(base);

    if (!psNuCAN->filter_active)
    {
        /* Default catch-all STD + EXT RX message objects when hardware filters are inactive */
        if (CAN_SetRxMsgObjAndMsk(base, MSG(0), CAN_STD_ID, 0U, 0U, TRUE) == FALSE)
        {
            return -RT_ERROR;
        }
        if ((RT_CANMSG_BOX_SZ > 1) &&
            (CAN_SetRxMsgObjAndMsk(base, MSG(1), CAN_EXT_ID, 0U, 0U, TRUE) == FALSE))
        {
            return -RT_ERROR;
        }
        return RT_EOK;
    }

    for (i = 0U; i < (rt_uint32_t)RT_CANMSG_BOX_SZ; i++)
    {
        const struct rt_can_filter_item *item;
        uint8_t id_type;
        uint32_t eff_mask;

        if (!psNuCAN->rx_slots[i].active)
        {
            continue;
        }

        item = &psNuCAN->rx_slots[i].item;
        id_type = (item->ide == RT_CAN_EXTID) ? CAN_EXT_ID : CAN_STD_ID;
        if (item->mode == 1)
        {
            /* Identifier list (exact match) mode */
            eff_mask = (item->ide == RT_CAN_EXTID) ? 0x1FFFFFFFUL : 0x7FFUL;
        }
        else
        {
            /* Identifier mask mode */
            eff_mask = item->mask;
        }

        if (CAN_SetRxMsgObjAndMsk(base, MSG(i), id_type, item->id, eff_mask, TRUE) == FALSE)
        {
            LOG_E("Failed to program RX MsgObj %u", (unsigned int)i);
            return -RT_ERROR;
        }
    }

    return RT_EOK;
}
static rt_bool_t nu_can_tx_box_is_busy(CAN_T *base, rt_uint32_t hw_box)
{
    if (hw_box < 16U)
    {
        return ((base->TXREQ1 & (1UL << hw_box)) != 0U) ? RT_TRUE : RT_FALSE;
    }
    return ((base->TXREQ2 & (1UL << (hw_box - 16U))) != 0U) ? RT_TRUE : RT_FALSE;
}
#endif /* RT_CAN_USING_HDR */

static void nu_can_isr(int vector, void *param)
{
    nu_can_t psNuCAN = (nu_can_t)param;
    CAN_T *base = psNuCAN->base;
    uint32_t u32IIDRstatus = CAN_GET_INT_PENDING_STATUS(base) & CAN_IIDR_INTID_Msk;

    RT_UNUSED(vector);

    /* Status Interrupt (Error status and Status change) */
    if (u32IIDRstatus == 0x00008000UL)
    {
        uint32_t u32Status = CAN_GET_INT_STATUS(base);
        uint32_t u32LEC = u32Status & CAN_STATUS_LEC_Msk;
        rt_bool_t is_basic = (((base->CON & CAN_CON_TEST_Msk) != 0U) &&
                              ((base->TEST & CAN_TEST_BASIC_Msk) != 0U))
                                 ? RT_TRUE
                                 : RT_FALSE;

        if ((u32Status & CAN_STATUS_TXOK_Msk) != 0U)
        {
            base->STATUS &= ~CAN_STATUS_TXOK_Msk;
            if (is_basic && ((psNuCAN->int_flag & RT_DEVICE_FLAG_INT_TX) != 0U))
            {
                rt_hw_can_isr(&psNuCAN->dev, RT_CAN_EVENT_TX_DONE);
            }
        }

        if (((u32Status & CAN_STATUS_RXOK_Msk) != 0U) ||
            (is_basic && ((base->IF[1].MCON & CAN_IF_MCON_NEWDAT_Msk) != 0U)))
        {
            base->STATUS &= ~CAN_STATUS_RXOK_Msk;
            if (is_basic && ((psNuCAN->int_flag & RT_DEVICE_FLAG_INT_RX) != 0U))
            {
                rt_hw_can_isr(&psNuCAN->dev, RT_CAN_EVENT_RX_IND);
            }
        }

        if ((u32LEC != RT_CAN_BUS_NO_ERR) && (u32LEC != NU_CAN_LEC_UNUSED))
        {
            struct rt_can_status *psCANStatus = &psNuCAN->dev.status;

            /* Preset LEC to 0x7 (unused) so the same bus error is not counted twice */
            base->STATUS = (base->STATUS & ~CAN_STATUS_LEC_Msk) | NU_CAN_LEC_UNUSED;
            psCANStatus->lasterrtype = u32LEC;

            switch (u32LEC)
            {
            case RT_CAN_BUS_ACK_ERR:
                psCANStatus->ackerrcnt++;
                CAN_DISABLE_AUTO_RETRANSMISSION(base);
                break;

            case RT_CAN_BUS_IMPLICIT_BIT_ERR:
            case RT_CAN_BUS_EXPLICIT_BIT_ERR:
                psCANStatus->biterrcnt++;
                break;

            case RT_CAN_BUS_BIT_PAD_ERR:
                psCANStatus->bitpaderrcnt++;
                break;

            case RT_CAN_BUS_FORMAT_ERR:
                psCANStatus->formaterrcnt++;
                break;

            case RT_CAN_BUS_CRC_ERR:
                psCANStatus->crcerrcnt++;
                break;

            default:
                break;
            }
        }

        psNuCAN->dev.status.errcode = ((u32Status & CAN_STATUS_BOFF_Msk) != 0U)    ? 4U
                                      : ((u32Status & CAN_STATUS_EPASS_Msk) != 0U) ? 2U
                                      : ((u32Status & CAN_STATUS_EWARN_Msk) != 0U) ? 1U
                                                                                   : 0U;
    }
#ifdef RT_CAN_USING_HDR
    else
    {
        rt_uint32_t guard = NU_CAN_MAX_MSG_OBJS;

        while ((u32IIDRstatus > 0U) && (u32IIDRstatus <= NU_CAN_MAX_MSG_OBJS) && (guard-- > 0U))
        {
            rt_uint32_t msg_idx = u32IIDRstatus - 1U;

            if (((psNuCAN->int_flag & RT_DEVICE_FLAG_INT_RX) != 0U) && (msg_idx < TX_MSG_ID_INDEX))
            {
                rt_uint32_t box_id;
                rt_bool_t handled = RT_FALSE;

                for (box_id = msg_idx; box_id < TX_MSG_ID_INDEX; box_id++)
                {
                    if (CAN_IsNewDataReceived(base, (uint8_t)box_id))
                    {
                        rt_hw_can_isr(&psNuCAN->dev, (int)(RT_CAN_EVENT_RX_IND | (box_id << 8)));
                        handled = RT_TRUE;
                    }
                    else
                    {
                        break;
                    }
                }
                if (!handled)
                {
                    CAN_CLR_INT_PENDING_BIT(base, (uint8_t)msg_idx);
                }
            }
            else if (((psNuCAN->int_flag & RT_DEVICE_FLAG_INT_TX) != 0U) && (msg_idx >= TX_MSG_ID_INDEX))
            {
                CAN_CLR_INT_PENDING_BIT(base, (uint8_t)msg_idx);
                rt_hw_can_isr(&psNuCAN->dev, (int)(RT_CAN_EVENT_TX_DONE | ((msg_idx - TX_MSG_ID_INDEX) << 8)));
            }
            else
            {
                CAN_CLR_INT_PENDING_BIT(base, (uint8_t)msg_idx);
            }

            u32IIDRstatus = CAN_GET_INT_PENDING_STATUS(base) & CAN_IIDR_INTID_Msk;
        }
    }
#endif
}

static rt_err_t nu_can_configure(struct rt_can_device *can, struct can_configure *cfg)
{
    nu_can_t psNuCAN = (nu_can_t)can;
    CAN_T *base;
    uint32_t u32CANMode;
    uint32_t u32ActualBaud;
    uint32_t u32Diff;

    RT_ASSERT(can != RT_NULL);
    RT_ASSERT(cfg != RT_NULL);

    base = psNuCAN->base;

    nu_sys_ip_reset(psNuCAN->rstidx);

    u32CANMode = (cfg->mode == RT_CAN_MODE_NORMAL) ? CAN_NORMAL_MODE : CAN_BASIC_MODE;

    /* Allow <= 1% clock divider rounding tolerance */
    u32ActualBaud = CAN_Open(base, cfg->baud_rate, u32CANMode);
    if ((u32ActualBaud == 0U) || (cfg->baud_rate == 0U))
    {
        goto exit_nu_can_configure;
    }
    u32Diff = (u32ActualBaud > cfg->baud_rate) ? (u32ActualBaud - cfg->baud_rate) : (cfg->baud_rate - u32ActualBaud);
    if ((u32Diff * 100U) > cfg->baud_rate)
    {
        goto exit_nu_can_configure;
    }

    switch (cfg->mode)
    {
    case RT_CAN_MODE_NORMAL:
#ifdef RT_CAN_USING_HDR
        CAN_LeaveTestMode(base);
        if (nu_can_apply_hw_filters(psNuCAN) != RT_EOK)
        {
            goto exit_nu_can_configure;
        }
#else
        CAN_EnterTestMode(base, CAN_TEST_BASIC_Msk);
#endif
        break;

    case RT_CAN_MODE_LISTEN:
        CAN_EnterTestMode(base, CAN_TEST_BASIC_Msk | CAN_TEST_SILENT_Msk);
        break;

    case RT_CAN_MODE_LOOPBACK:
        CAN_EnterTestMode(base, CAN_TEST_BASIC_Msk | CAN_TEST_LBACK_Msk);
        break;

    case RT_CAN_MODE_LOOPBACKANLISTEN:
        CAN_EnterTestMode(base, CAN_TEST_BASIC_Msk | CAN_TEST_SILENT_Msk | CAN_TEST_LBACK_Msk);
        break;

    default:
        LOG_E("Unsupported operating mode %u", (unsigned int)cfg->mode);
        goto exit_nu_can_configure;
    }

    can->status_indicate.ind = nu_can_status_cb;
    can->status_indicate.args = RT_NULL;

    nu_can_ie(psNuCAN);

    return RT_EOK;

exit_nu_can_configure:
    CAN_Close(base);
    return -RT_ERROR;
}

static rt_err_t nu_can_control(struct rt_can_device *can, int cmd, void *arg)
{
    rt_ubase_t argval = (rt_ubase_t)arg;
    nu_can_t psNuCAN = (nu_can_t)can;

    RT_ASSERT(can != RT_NULL);

    switch (cmd)
    {
    case RT_DEVICE_CTRL_SET_INT:
    {
        rt_base_t level = rt_hw_interrupt_disable();
        psNuCAN->int_flag |= (rt_uint32_t)argval;
        nu_can_ie(psNuCAN);
        rt_hw_interrupt_enable(level);
        break;
    }

    case RT_DEVICE_CTRL_CLR_INT:
    {
        rt_base_t level = rt_hw_interrupt_disable();
        psNuCAN->int_flag &= ~(rt_uint32_t)argval;
        nu_can_ie(psNuCAN);
        rt_hw_interrupt_enable(level);
        break;
    }

    case RT_CAN_CMD_SET_FILTER:
    {
#ifdef RT_CAN_USING_HDR
        struct rt_can_filter_config *filter_cfg = (struct rt_can_filter_config *)arg;
        rt_uint32_t used_mask = 0U;
        rt_uint32_t i;

        if ((filter_cfg == RT_NULL) || ((filter_cfg->count > 0U) && (filter_cfg->items == RT_NULL)))
        {
            return -RT_EINVAL;
        }
        if (filter_cfg->count > (rt_uint32_t)RT_CANMSG_BOX_SZ)
        {
            return -RT_EINVAL;
        }

        /* Validate all filter items before mutating active hardware/header state */
        if ((filter_cfg->actived != 0U) && (filter_cfg->count > 0U))
        {
            for (i = 0U; i < filter_cfg->count; i++)
            {
                rt_int32_t hdr_bank = (filter_cfg->items[i].hdr_bank == -1)
                                          ? (rt_int32_t)i
                                          : filter_cfg->items[i].hdr_bank;

                if ((hdr_bank < 0) || (hdr_bank >= RT_CANMSG_BOX_SZ))
                {
                    LOG_E("Invalid header bank %d for item %u", hdr_bank, (unsigned int)i);
                    return -RT_EINVAL;
                }
                if ((used_mask & (1UL << (rt_uint32_t)hdr_bank)) != 0U)
                {
                    LOG_E("Duplicate header bank %d in filter config", hdr_bank);
                    return -RT_EINVAL;
                }
                used_mask |= (1UL << (rt_uint32_t)hdr_bank);
            }
        }

        /* Purge unread frames and disconnect banks not retained in the new filter set */
        for (i = 0U; i < (rt_uint32_t)RT_CANMSG_BOX_SZ; i++)
        {
            psNuCAN->rx_slots[i].active = RT_FALSE;
            if ((used_mask & (1UL << i)) == 0U)
            {
                nu_can_purge_hdr_bank(can, i);
            }
        }

        if ((filter_cfg->actived != 0U) && (filter_cfg->count > 0U))
        {
            psNuCAN->filter_active = RT_TRUE;
            for (i = 0U; i < filter_cfg->count; i++)
            {
                rt_int32_t hdr_bank = (filter_cfg->items[i].hdr_bank == -1)
                                          ? (rt_int32_t)i
                                          : filter_cfg->items[i].hdr_bank;

                filter_cfg->items[i].hdr_bank = hdr_bank;
                psNuCAN->rx_slots[hdr_bank].active = RT_TRUE;
                psNuCAN->rx_slots[hdr_bank].item = filter_cfg->items[i];
                if (can->hdr != RT_NULL)
                {
                    can->hdr[hdr_bank].connected = 1;
                }
            }
        }
        else
        {
            psNuCAN->filter_active = RT_FALSE;
        }

        if (can->config.mode == RT_CAN_MODE_NORMAL)
        {
            return nu_can_apply_hw_filters(psNuCAN);
        }
        return RT_EOK;
#else
        return -RT_ENOSYS;
#endif
    }

    case RT_CAN_CMD_SET_MODE:
        if ((argval == RT_CAN_MODE_NORMAL) ||
            (argval == RT_CAN_MODE_LISTEN) ||
            (argval == RT_CAN_MODE_LOOPBACK) ||
            (argval == RT_CAN_MODE_LOOPBACKANLISTEN))
        {
            if (argval != can->config.mode)
            {
                can->config.mode = (rt_uint32_t)argval;
                return nu_can_configure(can, &can->config);
            }
        }
        else
        {
            return -RT_ERROR;
        }
        break;

    case RT_CAN_CMD_SET_BAUD:
        if ((argval == CAN1MBaud) ||
            (argval == CAN800kBaud) ||
            (argval == CAN500kBaud) ||
            (argval == CAN250kBaud) ||
            (argval == CAN125kBaud) ||
            (argval == CAN100kBaud) ||
            (argval == CAN50kBaud) ||
            (argval == CAN20kBaud) ||
            (argval == CAN10kBaud))
        {
            if (argval != can->config.baud_rate)
            {
                can->config.baud_rate = (rt_uint32_t)argval;
                return nu_can_configure(can, &can->config);
            }
        }
        else
        {
            return -RT_ERROR;
        }
        break;

    case RT_CAN_CMD_SET_PRIV:
        if ((argval != RT_CAN_MODE_PRIV) && (argval != RT_CAN_MODE_NOPRIV))
        {
            return -RT_ERROR;
        }
        if (argval != can->config.privmode)
        {
            can->config.privmode = (rt_uint32_t)argval;
            return nu_can_configure(can, &can->config);
        }
        break;

    case RT_CAN_CMD_START:
        if (argval != 0U)
        {
            return nu_can_configure(can, &can->config);
        }
        else
        {
            rt_base_t level = rt_hw_interrupt_disable();
            CAN_Close(psNuCAN->base);
            rt_hw_interrupt_mask(psNuCAN->irqn);
            rt_hw_interrupt_enable(level);
        }
        break;

    case RT_CAN_CMD_GET_STATUS:
    {
        rt_uint32_t errtype;
        rt_uint32_t status;

        if (arg == RT_NULL)
        {
            return -RT_EINVAL;
        }

        errtype = psNuCAN->base->ERR;
        status = CAN_GET_INT_STATUS(psNuCAN->base);

        /* Receive Error Counter (bits [14:8], bit 15 is RP flag) */
        can->status.rcverrcnt = (errtype >> 8) & 0x7FU;
        /* Transmit Error Counter */
        can->status.snderrcnt = errtype & 0xFFU;
        if ((status & CAN_STATUS_LEC_Msk) != NU_CAN_LEC_UNUSED)
        {
            can->status.lasterrtype = status & CAN_STATUS_LEC_Msk;
        }
        can->status.errcode = ((status & CAN_STATUS_BOFF_Msk) != 0U)    ? 4U
                              : ((status & CAN_STATUS_EPASS_Msk) != 0U) ? 2U
                              : ((status & CAN_STATUS_EWARN_Msk) != 0U) ? 1U
                                                                        : 0U;

        rt_memcpy(arg, &can->status, sizeof(struct rt_can_status));
        break;
    }

    default:
        return -RT_EINVAL;
    }

    return RT_EOK;
}

static rt_ssize_t nu_can_sendmsg(struct rt_can_device *can, const void *buf, rt_uint32_t boxno)
{
    STR_CANMSG_T tMsg = { 0 };
    const struct rt_can_msg *pmsg;
    nu_can_t psNuCAN = (nu_can_t)can;
    rt_uint32_t hw_box = boxno;

    RT_ASSERT(can != RT_NULL);
    RT_ASSERT(buf != RT_NULL);

    pmsg = (const struct rt_can_msg *)buf;

    if ((pmsg->ide == RT_CAN_STDID) && IS_CAN_STDID(pmsg->id))
    {
        tMsg.IdType = CAN_STD_ID;
        tMsg.Id = pmsg->id;
    }
    else if ((pmsg->ide == RT_CAN_EXTID) && IS_CAN_EXTID(pmsg->id))
    {
        tMsg.IdType = CAN_EXT_ID;
        tMsg.Id = pmsg->id;
    }
    else
    {
        return -RT_EINVAL;
    }

    if (pmsg->rtr == RT_CAN_DTR)
    {
        tMsg.FrameType = CAN_DATA_FRAME;
    }
    else if (pmsg->rtr == RT_CAN_RTR)
    {
        tMsg.FrameType = CAN_REMOTE_FRAME;
    }
    else
    {
        return -RT_EINVAL;
    }

    if (!IS_CAN_DLC(pmsg->len))
    {
        return -RT_EINVAL;
    }
    tMsg.DLC = pmsg->len;

    if ((pmsg->rtr == RT_CAN_DTR) && (pmsg->len > 0U))
    {
        rt_memcpy(&tMsg.Data[0], &pmsg->data[0], pmsg->len);
    }

#ifdef RT_CAN_USING_HDR
    {
        rt_bool_t is_basic = (((psNuCAN->base->CON & CAN_CON_TEST_Msk) != 0U) &&
                              ((psNuCAN->base->TEST & CAN_TEST_BASIC_Msk) != 0U))
                                 ? RT_TRUE
                                 : RT_FALSE;

        if (!is_basic)
        {
            hw_box += TX_MSG_ID_INDEX;
            if (hw_box >= NU_CAN_MAX_MSG_OBJS)
            {
                return -RT_EINVAL;
            }
            if (((can->parent.open_flag & RT_DEVICE_FLAG_INT_TX) == 0U) &&
                nu_can_tx_box_is_busy(psNuCAN->base, hw_box))
            {
                return -RT_EBUSY;
            }
        }
    }
#endif

    CAN_ENABLE_AUTO_RETRANSMISSION(psNuCAN->base);
    if (CAN_Transmit(psNuCAN->base, hw_box, &tMsg) == FALSE)
    {
        LOG_E("Failed transmit TX Msg in box %u", (unsigned int)hw_box);
        return -RT_ERROR;
    }

    return RT_EOK;
}

static rt_ssize_t nu_can_recvmsg(struct rt_can_device *can, void *buf, rt_uint32_t boxno)
{
    STR_CANMSG_T tMsg = { 0 };
    struct rt_can_msg *pmsg;
    nu_can_t psNuCAN = (nu_can_t)can;

    RT_ASSERT(can != RT_NULL);
    RT_ASSERT(buf != RT_NULL);

    pmsg = (struct rt_can_msg *)buf;

    if (CAN_Receive(psNuCAN->base, boxno, &tMsg) == FALSE)
    {
        LOG_D("No available RX Msg in box %u", (unsigned int)boxno);
        return -1;
    }

    pmsg->ide = (tMsg.IdType == CAN_STD_ID) ? RT_CAN_STDID : RT_CAN_EXTID;
    pmsg->rtr = (tMsg.FrameType == CAN_REMOTE_FRAME) ? RT_CAN_RTR : RT_CAN_DTR;
    pmsg->id = tMsg.Id;
    pmsg->len = (tMsg.DLC > sizeof(tMsg.Data)) ? sizeof(tMsg.Data) : tMsg.DLC;

#ifdef RT_CAN_USING_HDR
    if ((can->config.mode == RT_CAN_MODE_NORMAL) && (boxno < (rt_uint32_t)RT_CANMSG_BOX_SZ))
    {
        if (psNuCAN->filter_active && psNuCAN->rx_slots[boxno].active)
        {
            const struct rt_can_filter_item *item = &psNuCAN->rx_slots[boxno].item;

            if ((item->rmask != 0U) && (item->rtr != pmsg->rtr))
            {
                return -1;
            }
        }
        pmsg->hdr_index = (rt_int32_t)boxno;
        if ((can->hdr != RT_NULL) && (boxno < can->config.maxhdr) && psNuCAN->filter_active)
        {
            can->hdr[boxno].connected = 1;
        }
    }
    else
    {
        pmsg->hdr_index = -1;
    }
#endif

    if ((pmsg->rtr == RT_CAN_DTR) && (pmsg->len > 0U))
    {
        rt_memcpy(&pmsg->data[0], &tMsg.Data[0], pmsg->len);
    }

    return RT_EOK;
}

static int rt_hw_can_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    for (i = (CAN_START + 1); i < CAN_CNT; i++)
    {
        nu_can_arr[i].dev.config = nu_can_default_config;
#ifdef RT_CAN_USING_HDR
        nu_can_arr[i].dev.config.maxhdr = RT_CANMSG_BOX_SZ;
#endif

        rt_hw_interrupt_install(nu_can_arr[i].irqn, nu_can_isr, &nu_can_arr[i], nu_can_arr[i].name);
        rt_hw_interrupt_set_priority(nu_can_arr[i].irqn, IRQ_LEVEL_1);

        nu_sys_ipclk_enable(nu_can_arr[i].clkidx);

        ret = rt_hw_can_register(&nu_can_arr[i].dev, nu_can_arr[i].name, &nu_can_ops, RT_NULL);
        RT_ASSERT(ret == RT_EOK);
    }

    return (int)ret;
}
INIT_DEVICE_EXPORT(rt_hw_can_init);

#endif /* defined(BSP_USING_CAN) && defined(RT_USING_CAN) && (defined(BSP_USING_CAN0) || defined(BSP_USING_CAN1)) */
