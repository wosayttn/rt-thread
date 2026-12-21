/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.can"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* Private Define ---------------------------------------------------------------*/
#define RX_MSG_ID_INDEX     (0)
#define TX_MSG_ID_INDEX     (RT_CANMSG_BOX_SZ)
#define IS_CAN_STDID(STDID) ((STDID) <= 0x7FFU)
#define IS_CAN_EXTID(EXTID) ((EXTID) <= 0x1FFFFFFFU)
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

/* Private Typedef --------------------------------------------------------------*/
struct nu_can
{
    struct rt_can_device dev;
    char *name;
    CAN_T *base;
    IRQn_Type irqn;
    E_SYS_IPRST rstidx;
    E_SYS_IPCLK clkidx;
    uint32_t int_flag;
};
typedef struct nu_can *nu_can_t;

/* Private functions ------------------------------------------------------------*/
static rt_err_t nu_can_configure(struct rt_can_device *can, struct can_configure *cfg);
static rt_err_t nu_can_control(struct rt_can_device *can, int cmd, void *arg);
static rt_ssize_t nu_can_sendmsg(struct rt_can_device *can, const void *buf, rt_uint32_t boxno);
static rt_ssize_t nu_can_recvmsg(struct rt_can_device *can, void *buf, rt_uint32_t boxno);
static void nu_can_isr(int vector, void *param);

static struct nu_can nu_can_arr[] = {
#if defined(BSP_USING_CAN0)
    {
        .name = "can0",
        .base = CAN0,
        .irqn = IRQ_CAN0,
        .rstidx = CAN0RST,
        .clkidx = CAN0CKEN,
    },
#endif
#if defined(BSP_USING_CAN1)
    {
        .name = "can1",
        .base = CAN1,
        .irqn = IRQ_CAN1,
        .rstidx = CAN1RST,
        .clkidx = CAN1CKEN,
    },
#endif
}; /* struct nu_can */

/* Public functions ------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
static const struct rt_can_ops nu_can_ops = {
    .configure = nu_can_configure,
    .control = nu_can_control,
    .sendmsg = nu_can_sendmsg,
    .recvmsg = nu_can_recvmsg,
};

static const struct can_configure nu_can_default_config = NU_CAN_CONFIG_DEFAULT;

static void nu_can_ie(nu_can_t psNuCAN)
{
    uint32_t u32CanIE = CAN_CON_IE_Msk;

    if (psNuCAN->int_flag & (RT_DEVICE_FLAG_INT_RX | RT_DEVICE_FLAG_INT_TX))
    {
        u32CanIE |= CAN_CON_SIE_Msk;
    }
    else
    {
        u32CanIE &= ~CAN_CON_SIE_Msk;
    }

    if (psNuCAN->int_flag & RT_DEVICE_CAN_INT_ERR)
    {
        u32CanIE |= CAN_CON_EIE_Msk;
    }
    else
    {
        u32CanIE &= ~CAN_CON_EIE_Msk;
    }

    if (u32CanIE & (CAN_CON_SIE_Msk | CAN_CON_EIE_Msk))
    {
        CAN_EnableInt(psNuCAN->base, u32CanIE);

        /* Enable interrupt. */
        rt_hw_interrupt_umask(psNuCAN->irqn);
    }
    else
    {
        u32CanIE |= (CAN_CON_IE_Msk | CAN_CON_SIE_Msk | CAN_CON_EIE_Msk);
        CAN_DisableInt(psNuCAN->base, u32CanIE);

        /* Disable interrupt. */
        rt_hw_interrupt_mask(psNuCAN->irqn);
    }
}

static void nu_can_busoff_recovery(CAN_T *can)
{
    uint32_t regCon, regTest;

    regCon = can->CON;
    regTest = can->TEST;

    /* Release bus-off state by toggling INIT mode without blocking timer context. */
    CAN_EnterInitMode(can, regCon & ~(CAN_CON_IE_Msk | CAN_CON_SIE_Msk | CAN_CON_EIE_Msk));

    if (regCon & CAN_CON_TEST_Msk)
    {
        CAN_EnterTestMode(can, regTest);
    }

    CAN_LeaveInitMode(can);
    CAN_EnableInt(can, regCon & (CAN_CON_IE_Msk | CAN_CON_SIE_Msk | CAN_CON_EIE_Msk));
}

static rt_err_t nu_can_status_cb(struct rt_can_device *can, void *user_data)
{
    nu_can_t psNuCAN = (nu_can_t)can;
    uint32_t u32Status = CAN_GET_INT_STATUS(psNuCAN->base);

    /* Catch bus-off exception */
    if (u32Status & CAN_STATUS_BOFF_Msk)
    {
        /* Do bus-off recovery */
        nu_can_busoff_recovery(psNuCAN->base);
    }

    return RT_EOK;
}

/* Interrupt Handle Function  ----------------------------------------------------*/
static void nu_can_isr(int vector, void *param)
{
    nu_can_t psNuCAN = (nu_can_t)param;

    /* Get base address of CAN register */
    CAN_T *base = psNuCAN->base;

    /* Get interrupt event */
    uint32_t u32IIDRstatus = CAN_GET_INT_PENDING_STATUS(base) & CAN_IIDR_INTID_Msk;

    /* Check Status Interrupt Flag (Error status Int and Status change Int) */
    if (u32IIDRstatus == 0x00008000)
    {
        /**************************/
        /* Status Change interrupt*/
        /**************************/
        uint32_t u32Status = CAN_GET_INT_STATUS(base);
        rt_bool_t is_basic = (((base->CON & CAN_CON_TEST_Msk) != 0U) &&
                              ((base->TEST & CAN_TEST_BASIC_Msk) != 0U))
                                 ? RT_TRUE
                                 : RT_FALSE;

        if (u32Status & CAN_STATUS_TXOK_Msk)
        {
            base->STATUS &= ~CAN_STATUS_TXOK_Msk; /* Clear Tx Ok status */
            if (is_basic && (psNuCAN->int_flag & RT_DEVICE_FLAG_INT_TX))
            {
                rt_hw_can_isr(&psNuCAN->dev, RT_CAN_EVENT_TX_DONE);
            }
        }

        if ((u32Status & CAN_STATUS_RXOK_Msk) ||
            (is_basic && ((base->IF[1].MCON & CAN_IF_MCON_NEWDAT_Msk) != 0U)))
        {
            base->STATUS &= ~CAN_STATUS_RXOK_Msk; /* Clear Rx Ok status */
            if (is_basic && (psNuCAN->int_flag & RT_DEVICE_FLAG_INT_RX))
            {
                rt_hw_can_isr(&psNuCAN->dev, RT_CAN_EVENT_RX_IND);
            }
        }
        /**************************/
        /* Error Status interrupt */
        /**************************/
        if (u32Status & CAN_STATUS_EWARN_Msk)
        {
            struct rt_can_status *psCANStatus = &psNuCAN->dev.status;
            uint32_t u32LEC = u32Status & CAN_STATUS_LEC_Msk;
            switch (u32LEC)
            {
            case RT_CAN_BUS_NO_ERR: /* No Error */
                break;

            /* For transmitting exceptions */
            case RT_CAN_BUS_ACK_ERR: /* ACK ERROR */
                psCANStatus->ackerrcnt++;
                /* To avoid stuck in ISR by enabling Disable Auto-Retransmission(DAR). */
                CAN_DISABLE_AUTO_RETRANSMISSION(base);
                break;

            case RT_CAN_BUS_IMPLICIT_BIT_ERR: /* Bit1 */
            case RT_CAN_BUS_EXPLICIT_BIT_ERR: /* Bit0 */
                psCANStatus->biterrcnt++;
                break;

            /* For receiving exceptions */
            case RT_CAN_BUS_BIT_PAD_ERR: /* Stuff Error */
                psCANStatus->bitpaderrcnt++;
                break;

            case RT_CAN_BUS_FORMAT_ERR: /* Form Error */
                psCANStatus->formaterrcnt++;
                break;

            case RT_CAN_BUS_CRC_ERR: /* CRC Error */
                psCANStatus->crcerrcnt++;
                break;

            default:
                break;
            }
        }
    }
#ifdef RT_CAN_USING_HDR
    /* IntId: 0x0001-0x0020, Number of Message Object which caused the interrupt. */
    else
    {
        int max_iter = 32;

        while (u32IIDRstatus > 0 && u32IIDRstatus <= 32 && max_iter-- > 0)
        {
            u32IIDRstatus--; /* Get zero-based index. */

            if ((psNuCAN->int_flag & RT_DEVICE_FLAG_INT_RX) && (u32IIDRstatus < TX_MSG_ID_INDEX))
            {
                int i32MsgBoxId;

                for (i32MsgBoxId = u32IIDRstatus; i32MsgBoxId < TX_MSG_ID_INDEX; i32MsgBoxId++)
                {
                    if (CAN_IsNewDataReceived(base, i32MsgBoxId))
                    {
                        rt_hw_can_isr(&psNuCAN->dev, (RT_CAN_EVENT_RX_IND | ((i32MsgBoxId) << 8)));
                    }
                    else
                    {
                        break;
                    }
                }
                CAN_CLR_INT_PENDING_BIT(base, u32IIDRstatus);
            }
            else if ((psNuCAN->int_flag & RT_DEVICE_FLAG_INT_TX) &&
                     (u32IIDRstatus >= TX_MSG_ID_INDEX))
            {
                rt_hw_can_isr(&psNuCAN->dev, RT_CAN_EVENT_TX_DONE | ((u32IIDRstatus - TX_MSG_ID_INDEX) << 8));
                CAN_CLR_INT_PENDING_BIT(base, u32IIDRstatus);
            }
            else
            {
                CAN_CLR_INT_PENDING_BIT(base, u32IIDRstatus);
            }

            u32IIDRstatus = CAN_GET_INT_PENDING_STATUS(base) & CAN_IIDR_INTID_Msk;
        }
    }
#endif
}

static rt_err_t nu_can_configure(struct rt_can_device *can, struct can_configure *cfg)
{
    nu_can_t psNuCAN = (nu_can_t)can;
    uint32_t u32CANMode;
    uint32_t u32ActualBaud;
    uint32_t u32Diff;

    RT_ASSERT(can);
    RT_ASSERT(cfg);

    /* Get base address of CAN register */
    CAN_T *base = psNuCAN->base;

    /* Reset this module */
    nu_sys_ip_reset(psNuCAN->rstidx);

    u32CANMode = (cfg->mode == RT_CAN_MODE_NORMAL) ? CAN_NORMAL_MODE : CAN_BASIC_MODE;

    /* Set the CAN Bit Rate and Operating mode (allow <= 1% clock divider rounding tolerance). */
    u32ActualBaud = CAN_Open(base, cfg->baud_rate, u32CANMode);
    if (u32ActualBaud == 0 || cfg->baud_rate == 0)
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
        LOG_E("Unsupported Operating mode");
        goto exit_nu_can_configure;
    }

    /* register status indication function */
    can->status_indicate.ind = nu_can_status_cb;
    can->status_indicate.args = RT_NULL;

    nu_can_ie(psNuCAN);

    return RT_EOK;

exit_nu_can_configure:

    CAN_Close(base);

    return -RT_ERROR;
}

static int CAN_DumpRxMsgObj(CAN_T *tCAN, uint8_t u8MsgObj)
{
    uint8_t u8IdType;
    uint32_t u32Id;
    uint32_t u32IdMask;
    uint8_t u8IsSingleOrFifoLast;
    int ret;

    ret = CAN_GetRxMsgObjAndMsk(tCAN,
                                u8MsgObj,
                                &u8IdType,
                                &u32Id,
                                &u32IdMask,
                                &u8IsSingleOrFifoLast);

    LOG_D("MsgObj %d:", u8MsgObj);
    LOG_D("  ID Type: %s", (u8IdType == CAN_EXT_ID) ? "Extended" : "Standard");
    LOG_D("  ID: 0x%08x", u32Id);
    LOG_D("  ID Mask: 0x%08x", u32IdMask);
    LOG_D("  Is Single or FIFO Last: %s",
          (u8IsSingleOrFifoLast) ? "Yes" : "No");

    return ret;
}

/* Invalidate RX message objects only (preserve TX objects at TX_MSG_ID_INDEX..31). */
static void CAN_InitialRxMsgObjs(CAN_T *tCAN)
{
    int i;

    for (i = RX_MSG_ID_INDEX; i < TX_MSG_ID_INDEX; i++)
    {
        CAN_InitialMsgObj(tCAN, i);
    }
}

static rt_err_t nu_can_control(struct rt_can_device *can, int cmd, void *arg)
{
    rt_uint32_t argval = (rt_uint32_t)arg;
    nu_can_t psNuCAN = (nu_can_t)can;

    RT_ASSERT(can);

    switch (cmd)
    {
    case RT_DEVICE_CTRL_SET_INT:
        psNuCAN->int_flag |= argval;
        nu_can_ie(psNuCAN);
        break;

    case RT_DEVICE_CTRL_CLR_INT:
        psNuCAN->int_flag &= ~argval;
        nu_can_ie(psNuCAN);
        break;

    case RT_CAN_CMD_SET_FILTER:
    {
        struct rt_can_filter_config *filter_cfg = (struct rt_can_filter_config *)arg;

        if (filter_cfg == RT_NULL || (filter_cfg->count > 0 && filter_cfg->items == RT_NULL))
        {
            return -RT_EINVAL;
        }

        CAN_InitialRxMsgObjs(psNuCAN->base);

        for (int i = 0; i < (int)filter_cfg->count; i++)
        {
            int hdr_bank = filter_cfg->items[i].hdr_bank;

            if (hdr_bank == -1)
            {
                hdr_bank = i;
            }
            if (hdr_bank < 0 || hdr_bank >= RT_CANMSG_BOX_SZ)
            {
                LOG_E("Invalid header bank %d for item %d", hdr_bank, i);
                return -RT_EINVAL;
            }

            int MsgBoxID = MSG(hdr_bank);
            LOG_D("[%d](MsgBoxID:%d) id: 0x%08x, ide:%d, mask:0x%08x, Element: %s",
                  i,
                  MsgBoxID,
                  filter_cfg->items[i].id,
                  filter_cfg->items[i].ide,
                  filter_cfg->items[i].mask,
                  filter_cfg->items[i].mode ? "Latest" : "Specified");

            /* Set item as specified or latest element in RX FIFO */
            if (CAN_SetRxMsgObjAndMsk(psNuCAN->base,
                                      MsgBoxID,
                                      filter_cfg->items[i].ide,
                                      filter_cfg->items[i].id,
                                      filter_cfg->items[i].mask,
                                      (filter_cfg->items[i].mode == 1) ? TRUE : FALSE) == FALSE)
            {
                LOG_E("Failed to set filter item %d", i);
                return -RT_ERROR;
            }

            CAN_DumpRxMsgObj(psNuCAN->base, MsgBoxID);
        }
    }
    break;

    case RT_CAN_CMD_SET_MODE:
        if ((argval == RT_CAN_MODE_NORMAL) ||
            (argval == RT_CAN_MODE_LISTEN) ||
            (argval == RT_CAN_MODE_LOOPBACK) ||
            (argval == RT_CAN_MODE_LOOPBACKANLISTEN))
        {
            if (argval != can->config.mode)
            {
                can->config.mode = argval;
                return nu_can_configure(can, &can->config);
            }
        }
        else
        {
            return -RT_ERROR;
        }
        break;

    case RT_CAN_CMD_SET_BAUD:
    {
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
                can->config.baud_rate = argval;
                return nu_can_configure(can, &can->config);
            }
        }
        else
        {
            return -RT_ERROR;
        }
    }
    break;

    case RT_CAN_CMD_SET_PRIV:
        if (argval != RT_CAN_MODE_PRIV &&
            argval != RT_CAN_MODE_NOPRIV)
        {
            return -RT_ERROR;
        }
        if (argval != can->config.privmode)
        {
            can->config.privmode = argval;
            return nu_can_configure(can, &can->config);
        }
        break;

    case RT_CAN_CMD_GET_STATUS:
    {
        rt_uint32_t errtype, status;
        if (arg == RT_NULL)
        {
            return -RT_EINVAL;
        }

        errtype = psNuCAN->base->ERR;
        status = CAN_GET_INT_STATUS(psNuCAN->base);

        /* Receive Error Counter (bits [14:8], bit 15 is RP flag). */
        can->status.rcverrcnt = (errtype >> 8) & 0x7FU;

        /* Transmit Error Counter */
        can->status.snderrcnt = (errtype & 0xFFU);

        /* Last Error Type */
        can->status.lasterrtype = status & CAN_STATUS_LEC_Msk;

        /* Status error code */
        can->status.errcode = (status & CAN_STATUS_BOFF_Msk) ? 4 : (status & CAN_STATUS_EPASS_Msk) ? 2
                                                               : (status & CAN_STATUS_EWARN_Msk)   ? 1
                                                                                                   : 0;

        rt_memcpy(arg, &can->status, sizeof(struct rt_can_status));
    }
    break;

    default:
        return -RT_EINVAL;
    }

    return RT_EOK;
}

static rt_ssize_t nu_can_sendmsg(struct rt_can_device *can, const void *buf, rt_uint32_t boxno)
{
    STR_CANMSG_T tMsg = { 0 };
    struct rt_can_msg *pmsg;
    nu_can_t psNuCAN = (nu_can_t)can;

    RT_ASSERT(can);
    RT_ASSERT(buf);

    pmsg = (struct rt_can_msg *)buf;

    if (pmsg->ide == RT_CAN_STDID && IS_CAN_STDID(pmsg->id))
    {
        /* Standard ID (11 bits)*/
        tMsg.IdType = CAN_STD_ID;
        tMsg.Id = pmsg->id;
    }
    else if (pmsg->ide == RT_CAN_EXTID && IS_CAN_EXTID(pmsg->id))
    {
        /* Extended ID (29 bits)*/
        tMsg.IdType = CAN_EXT_ID;
        tMsg.Id = pmsg->id;
    }
    else
    {
        goto exit_nu_can_sendmsg;
    }

    if (pmsg->rtr == RT_CAN_DTR)
    {
        /* Data frame */
        tMsg.FrameType = CAN_DATA_FRAME;
    }
    else if (pmsg->rtr == RT_CAN_RTR)
    {
        /* Remote frame */
        tMsg.FrameType = CAN_REMOTE_FRAME;
    }
    else
    {
        goto exit_nu_can_sendmsg;
    }

    /* Check the parameters */
    if (IS_CAN_DLC(pmsg->len))
    {
        tMsg.DLC = pmsg->len;
    }
    else
    {
        goto exit_nu_can_sendmsg;
    }

    if ((pmsg->rtr == RT_CAN_DTR) && (pmsg->len > 0))
    {
        rt_memcpy(&tMsg.Data[0], &pmsg->data[0], pmsg->len);
    }

#ifdef RT_CAN_USING_HDR
    /* Hardware filter messages are valid */
    boxno += TX_MSG_ID_INDEX;
#endif

    /* Configure Msg RAM and send the Msg in the RAM. */
    CAN_ENABLE_AUTO_RETRANSMISSION(psNuCAN->base);
    if (CAN_Transmit(psNuCAN->base, boxno, &tMsg) == FALSE)
    {
        LOG_E("Failed transmit TX Msg in %d box.", boxno);

        goto exit_nu_can_sendmsg;
    }

    return RT_EOK;

exit_nu_can_sendmsg:

    return -RT_ERROR;
}

static rt_ssize_t nu_can_recvmsg(struct rt_can_device *can, void *buf, rt_uint32_t boxno)
{
    STR_CANMSG_T tMsg = { 0 };
    struct rt_can_msg *pmsg;
    nu_can_t psNuCAN = (nu_can_t)can;

    RT_ASSERT(can);
    RT_ASSERT(buf);

    pmsg = (struct rt_can_msg *)buf;

    /* get data */
    if (CAN_Receive(psNuCAN->base, boxno, &tMsg) == FALSE)
    {
        LOG_D("No available RX Msg in %d box.", boxno);
        return -1;
    }

#ifdef RT_CAN_USING_HDR
    /* Hardware filter messages are valid */
    pmsg->hdr_index = boxno;
#endif

    pmsg->ide = (tMsg.IdType == CAN_STD_ID) ? RT_CAN_STDID : RT_CAN_EXTID;
    pmsg->rtr = (tMsg.FrameType == CAN_REMOTE_FRAME) ? RT_CAN_RTR : RT_CAN_DTR;
    pmsg->id = tMsg.Id;
    pmsg->len = pmsg->rtr ? 0 : tMsg.DLC;

    if ((pmsg->rtr == RT_CAN_DTR) && pmsg->len > 0)
    {
        rt_memcpy(&pmsg->data[0], &tMsg.Data[0], pmsg->len);
    }

    return RT_EOK;
}

/**
 * Hardware CAN Initialization
 */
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

        /* Register CAN ISR */
        rt_hw_interrupt_install(nu_can_arr[i].irqn, nu_can_isr, &nu_can_arr[i], nu_can_arr[i].name);
        rt_hw_interrupt_set_priority(nu_can_arr[i].irqn, IRQ_LEVEL_1);

        /* Enable IP engine clock */
        nu_sys_ipclk_enable(nu_can_arr[i].clkidx);

        /* Register can device */
        ret = rt_hw_can_register(&nu_can_arr[i].dev, nu_can_arr[i].name, &nu_can_ops, NULL);
        RT_ASSERT(ret == RT_EOK);
    }

    return (int)ret;
}
INIT_DEVICE_EXPORT(rt_hw_can_init);
