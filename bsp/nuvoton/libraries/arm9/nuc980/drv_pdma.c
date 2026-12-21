/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"
#include <drv_pdma.h>
#include <nu_bitutil.h>
#include <rtdevice.h>
#include <rthw.h>
#include <rtthread.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.pdma"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

// RT_DEV_NAME_PREFIX pdma

#ifndef NU_PDMA_MEMFUN_ACTOR_MAX
#define NU_PDMA_MEMFUN_ACTOR_MAX (4)
#endif

#define NU_PDMA_SG_TBL_MAXSIZE (NU_PDMA_SG_LIMITED_DISTANCE / sizeof(DSCT_T))

#define NU_PDMA_CH_MAX            (2U * PDMA_CH_MAX) /* Specify maximum channels of PDMA */
#define NU_PDMA_CH_Pos            (0U)               /* Specify first channel number of PDMA */
#define NU_PDMA_CH_Msk            (((1UL << NU_PDMA_CH_MAX) - 1UL) << NU_PDMA_CH_Pos)
#define NU_PDMA_CH_HALF_Msk       (((1UL << PDMA_CH_MAX) - 1UL) << NU_PDMA_CH_Pos)
#define NU_PDMA_GET_BASE(ch)      (PDMA_T *)((((ch) / (int)PDMA_CH_MAX) > 0) ? PDMA1_BA : PDMA0_BA)
#define NU_PDMA_GET_MOD_CHIDX(ch) ((rt_uint32_t)((ch) % (int)PDMA_CH_MAX))

/* Private typedef --------------------------------------------------------------*/
struct nu_pdma_periph_ctl
{
    uint32_t m_u32Peripheral;
    nu_pdma_memctrl_t m_eMemCtl;
};
typedef struct nu_pdma_periph_ctl nu_pdma_periph_ctl_t;

struct nu_pdma_chn
{
    struct nu_pdma_chn_cb m_sCB_Event;
    struct nu_pdma_chn_cb m_sCB_Trigger;
    struct nu_pdma_chn_cb m_sCB_Disable;

    nu_pdma_desc_t *m_ppsSgtbl;
    uint32_t m_u32WantedSGTblNum;

    uint32_t m_u32EventFilter;
    uint32_t m_u32IdleTimeout_us;
    nu_pdma_periph_ctl_t m_spPeripCtl;
};
typedef struct nu_pdma_chn nu_pdma_chn_t;

struct nu_pdma_memfun_actor
{
    int m_i32ChannID;
    uint32_t m_u32Result;
    rt_sem_t m_psSemMemFun;
};
typedef struct nu_pdma_memfun_actor *nu_pdma_memfun_actor_t;

/* Private functions ------------------------------------------------------------*/
static int nu_pdma_peripheral_set(uint32_t u32PeriphType);
static void nu_pdma_init(void);
static void nu_pdma_channel_enable(int i32ChannID);
static void nu_pdma_channel_disable(int i32ChannID);
static void nu_pdma_channel_reset(int i32ChannID);
static rt_err_t nu_pdma_timeout_set(int i32ChannID, int i32Timeout_us);
static void nu_pdma_periph_ctrl_fill(int i32ChannID, int i32CtlPoolIdx);
static rt_ssize_t nu_pdma_memfun(void *dest, void *src, uint32_t u32DataWidth, unsigned int u32TransferCnt, nu_pdma_memctrl_t eMemCtl);
static void nu_pdma_memfun_cb(void *pvUserData, uint32_t u32Events);
static void nu_pdma_memfun_actor_init(void);
static int nu_pdma_memfun_employ(void);
static int nu_pdma_non_transfer_count_get(int32_t i32ChannID);
static void _nu_pdma_free_sgtbls(nu_pdma_chn_t *psPdmaChann);
#if defined(CONFIG_PDMA_WORKQUEUE)
static void nu_pdma_workqueue_fun(struct rt_work *work, void *work_data);
#endif

/* Public functions -------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
static volatile int nu_pdma_inited = 0;
static volatile uint32_t nu_pdma_chn_mask = 0;

static inline rt_bool_t nu_pdma_ch_valid(int ch)
{
    return (ch >= (int)NU_PDMA_CH_Pos) && (ch < (int)NU_PDMA_CH_MAX) &&
           ((nu_pdma_chn_mask & (1UL << ch)) != 0UL);
}
static nu_pdma_chn_t nu_pdma_chn_arr[NU_PDMA_CH_MAX];
static volatile uint32_t nu_pdma_memfun_actor_mask = 0;
static volatile uint32_t nu_pdma_memfun_actor_maxnum = 0;
static rt_sem_t nu_pdma_memfun_actor_pool_sem = RT_NULL;
static rt_mutex_t nu_pdma_memfun_actor_pool_lock = RT_NULL;
static void nu_pdma_isr(int vector, void *pvdata);

static const nu_pdma_periph_ctl_t g_nu_pdma_peripheral_ctl_pool[] = {
    // M2M
    { PDMA_MEM, eMemCtl_SrcInc_DstInc },

    // M2P

    { PDMA_UART0_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_UART1_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_UART2_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_UART3_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_UART4_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_UART5_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_UART6_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_UART7_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_UART8_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_UART9_TX, eMemCtl_SrcInc_DstFix },

    { PDMA_QSPI0_TX, eMemCtl_SrcInc_DstFix },

    { PDMA_SPI0_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_SPI1_TX, eMemCtl_SrcInc_DstFix },

    { PDMA_I2C0_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_I2C1_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_I2C2_TX, eMemCtl_SrcInc_DstFix },
    { PDMA_I2C3_TX, eMemCtl_SrcInc_DstFix },

    // P2M
    { PDMA_UART0_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_UART1_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_UART2_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_UART3_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_UART4_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_UART5_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_UART6_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_UART7_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_UART8_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_UART9_RX, eMemCtl_SrcFix_DstInc },

    { PDMA_QSPI0_RX, eMemCtl_SrcFix_DstInc },

    { PDMA_SPI0_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_SPI1_RX, eMemCtl_SrcFix_DstInc },

    { PDMA_I2C0_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_I2C1_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_I2C2_RX, eMemCtl_SrcFix_DstInc },
    { PDMA_I2C3_RX, eMemCtl_SrcFix_DstInc },

};
#define NU_PERIPHERAL_SIZE (sizeof(g_nu_pdma_peripheral_ctl_pool) / sizeof(g_nu_pdma_peripheral_ctl_pool[0]))

static struct nu_pdma_memfun_actor nu_pdma_memfun_actor_arr[NU_PDMA_MEMFUN_ACTOR_MAX];

static int nu_pdma_peripheral_set(uint32_t u32PeriphType)
{
    int idx = 0;

    while (idx < NU_PERIPHERAL_SIZE)
    {
        if (g_nu_pdma_peripheral_ctl_pool[idx].m_u32Peripheral == u32PeriphType)
        {
            return idx;
        }
        idx++;
    }

    // Not such peripheral
    return -1;
}

static void nu_pdma_periph_ctrl_fill(int i32ChannID, int i32CtlPoolIdx)
{
    nu_pdma_chn_t *psPdmaChann = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos];
    psPdmaChann->m_spPeripCtl.m_u32Peripheral = g_nu_pdma_peripheral_ctl_pool[i32CtlPoolIdx].m_u32Peripheral;
    psPdmaChann->m_spPeripCtl.m_eMemCtl = g_nu_pdma_peripheral_ctl_pool[i32CtlPoolIdx].m_eMemCtl;
}

static void nu_pdma_init(void)
{
    rt_base_t level;

    level = rt_hw_interrupt_disable();
    if (nu_pdma_inited)
    {
        rt_hw_interrupt_enable(level);
        return;
    }

    nu_pdma_chn_mask = ~(NU_PDMA_CH_Msk);
    rt_memset(nu_pdma_chn_arr, 0x00, NU_PDMA_CH_MAX * sizeof(nu_pdma_chn_t));

    nu_sys_ipclk_enable(PDMA0CKEN);
    nu_sys_ipclk_enable(PDMA1CKEN);

    nu_sys_ip_reset(PDMA0RST);
    nu_sys_ip_reset(PDMA1RST);

    /* Initialize PDMA0 setting */
    PDMA_Open(PDMA0, NU_PDMA_CH_HALF_Msk);
    PDMA_Close(PDMA0);

    /* Register PDMA0 ISR */
    rt_hw_interrupt_install(IRQ_PDMA0, nu_pdma_isr, (void *)PDMA0, "pdma0");
    rt_hw_interrupt_umask(IRQ_PDMA0);

    /* Initialize PDMA1 setting */
    PDMA_Open(PDMA1, NU_PDMA_CH_HALF_Msk);
    PDMA_Close(PDMA1);

    /* Register PDMA1 ISR */
    rt_hw_interrupt_install(IRQ_PDMA1, nu_pdma_isr, (void *)PDMA1, "pdma1");
    rt_hw_interrupt_umask(IRQ_PDMA1);

    /* Assign first SG table address to SRAM's start address */
    PDMA0->SCATBA = PDMA1->SCATBA = BOARD_SDRAM_START;

    nu_pdma_inited = 1;
    rt_hw_interrupt_enable(level);
}

static void nu_pdma_channel_enable(int i32ChannID)
{
    PDMA_T *PDMA = NU_PDMA_GET_BASE(i32ChannID);
    PDMA_Open(PDMA, 1UL << NU_PDMA_GET_MOD_CHIDX(i32ChannID));
}

static inline void nu_pdma_channel_disable(int i32ChannID)
{
    PDMA_T *PDMA = NU_PDMA_GET_BASE(i32ChannID);
    PDMA->CHCTL &= ~(1UL << NU_PDMA_GET_MOD_CHIDX(i32ChannID));
}

static inline void nu_pdma_channel_reset(int i32ChannID)
{
    PDMA_T *PDMA = NU_PDMA_GET_BASE(i32ChannID);
    PDMA->CHRST = (1UL << NU_PDMA_GET_MOD_CHIDX(i32ChannID));
}

void nu_pdma_channel_terminate(int i32ChannID)
{
    PDMA_T *PDMA;

    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_pdma_channel_terminate;
    }

    PDMA = NU_PDMA_GET_BASE(i32ChannID);

    /* Reset specified channel ID */
    nu_pdma_channel_reset(i32ChannID);

    /* Clean descriptor table control register. */
    PDMA->DSCT[NU_PDMA_GET_MOD_CHIDX(i32ChannID)].CTL = 0UL;

    PDMA->CHCTL |= (1UL << NU_PDMA_GET_MOD_CHIDX(i32ChannID));

exit_pdma_channel_terminate:

    return;
}

static rt_err_t nu_pdma_timeout_set(int i32ChannID, int i32Timeout_us)
{
    rt_err_t ret = -RT_EINVAL;
    PDMA_T *PDMA = RT_NULL;
    rt_uint32_t mod_ch;

    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_timeout_set;
    }

    PDMA = NU_PDMA_GET_BASE(i32ChannID);
    mod_ch = NU_PDMA_GET_MOD_CHIDX(i32ChannID);

    nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_u32IdleTimeout_us = (i32Timeout_us > 0) ? (uint32_t)i32Timeout_us : 0U;

    if ((i32Timeout_us > 0) && (mod_ch < PDMA_CH_MAX))
    {
        rt_uint64_t u64Hclk = (rt_uint64_t)sysGetClock(SYS_HCLK) * 1000000ULL;
        rt_uint64_t u64Cycles = ((rt_uint64_t)(rt_uint32_t)i32Timeout_us * u64Hclk) / 1000000ULL;
        rt_uint64_t u64Cnt = 0ULL;
        rt_uint32_t u32Divider = 0U;
        rt_uint32_t u32TOutCnt = 0U;

        for (u32Divider = 0U; u32Divider < 8U; u32Divider++)
        {
            u64Cnt = u64Cycles >> (8U + u32Divider);
            if (u64Cnt <= 0xFFFFULL)
            {
                break;
            }
        }

        if (u32Divider >= 8U)
        {
            u32Divider = 7U;
            u32TOutCnt = 0xFFFFU;
        }
        else
        {
            u32TOutCnt = (u64Cnt == 0ULL) ? 1U : (rt_uint32_t)u64Cnt;
        }

        PDMA_DisableTimeout(PDMA, 1UL << mod_ch);
        PDMA_EnableInt(PDMA, mod_ch, PDMA_INT_TIMEOUT);

        if (mod_ch < 8U)
        {
            rt_uint32_t shift = mod_ch * 4U;
            PDMA->TOUTPSC = (PDMA->TOUTPSC & ~(0x7UL << shift)) | (u32Divider << shift);
        }
        else
        {
            rt_uint32_t shift = (mod_ch - 8U) * 4U;
            PDMA->TOUTPSC2 = (PDMA->TOUTPSC2 & ~(0x7UL << shift)) | (u32Divider << shift);
        }

        PDMA_SetTimeOut(PDMA, mod_ch, 1U, u32TOutCnt);
        ret = RT_EOK;
    }
    else
    {
        PDMA_DisableInt(PDMA, mod_ch, PDMA_INT_TIMEOUT);
        PDMA_DisableTimeout(PDMA, 1UL << mod_ch);
        ret = RT_EOK;
    }

exit_nu_pdma_timeout_set:

    return ret;
}

int nu_pdma_channel_allocate(int32_t i32PeripType)
{
    int i, i32PeripCtlIdx;
    rt_base_t level;

    nu_pdma_init();

    if ((i32PeripCtlIdx = nu_pdma_peripheral_set(i32PeripType)) < 0)
    {
        goto exit_nu_pdma_channel_allocate;
    }

    level = rt_hw_interrupt_disable();
    /* Find the position of first '0' in nu_pdma_chn_mask. */
    i = nu_cto(nu_pdma_chn_mask);
    if (i < (int)NU_PDMA_CH_MAX)
    {
        nu_pdma_chn_mask |= (1UL << i);
        rt_memset(nu_pdma_chn_arr + i - NU_PDMA_CH_Pos, 0x00, sizeof(nu_pdma_chn_t));

        /* Set idx number of g_nu_pdma_peripheral_ctl_pool */
        nu_pdma_periph_ctrl_fill(i, i32PeripCtlIdx);

        /* Reset channel */
        nu_pdma_channel_reset(i);

        nu_pdma_channel_enable(i);
        rt_hw_interrupt_enable(level);

        return i;
    }
    rt_hw_interrupt_enable(level);

exit_nu_pdma_channel_allocate:
    /* No channel available */
    return -RT_ERROR;
}

rt_err_t nu_pdma_channel_free(int i32ChannID)
{
    rt_err_t ret = -RT_EINVAL;
    rt_base_t level;

    if (!nu_pdma_inited)
    {
        goto exit_nu_pdma_channel_free;
    }

    if (nu_pdma_ch_valid(i32ChannID))
    {
        nu_pdma_chn_t *psPdmaChann = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos];

        level = rt_hw_interrupt_disable();
        nu_pdma_channel_disable(i32ChannID);
        nu_pdma_chn_mask &= ~(1UL << i32ChannID);
        rt_hw_interrupt_enable(level);

        _nu_pdma_free_sgtbls(psPdmaChann);
        ret = RT_EOK;
    }
exit_nu_pdma_channel_free:

    return ret;
}

rt_err_t nu_pdma_filtering_set(int i32ChannID, uint32_t u32EventFilter)
{
    rt_err_t ret = -RT_EINVAL;
    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_filtering_set;
    }

    nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_u32EventFilter = u32EventFilter;

    ret = RT_EOK;

exit_nu_pdma_filtering_set:

    return ret;
}

uint32_t nu_pdma_filtering_get(int i32ChannID)
{
    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_filtering_get;
    }

    return nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_u32EventFilter;

exit_nu_pdma_filtering_get:

    return 0;
}

rt_err_t nu_pdma_callback_register(int i32ChannID, nu_pdma_chn_cb_t psChnCb)
{
    rt_err_t ret = -RT_EINVAL;
    nu_pdma_chn_cb_t psChnCb_Current = RT_NULL;
    rt_base_t level;

    if (psChnCb == RT_NULL)
    {
        goto exit_nu_pdma_callback_register;
    }

    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_callback_register;
    }

    switch (psChnCb->m_eCBType)
    {
    case eCBType_Event:
        psChnCb_Current = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_sCB_Event;
        break;
    case eCBType_Trigger:
        psChnCb_Current = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_sCB_Trigger;
        break;
    case eCBType_Disable:
        psChnCb_Current = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_sCB_Disable;
        break;
    default:
        goto exit_nu_pdma_callback_register;
    }

    level = rt_hw_interrupt_disable();
#if defined(CONFIG_PDMA_WORKQUEUE)
    psChnCb_Current->m_bUseWQT = psChnCb->m_bUseWQT;
    rt_work_init(&psChnCb_Current->work, nu_pdma_workqueue_fun, psChnCb_Current);
#endif
    psChnCb_Current->m_eCBType = psChnCb->m_eCBType;
    psChnCb_Current->m_pfnCBHandler = psChnCb->m_pfnCBHandler;
    psChnCb_Current->m_pvUserData = psChnCb->m_pvUserData;
    rt_hw_interrupt_enable(level);

    ret = RT_EOK;

exit_nu_pdma_callback_register:

    return ret;
}

nu_pdma_cb_handler_t nu_pdma_callback_hijack(int i32ChannID, nu_pdma_cbtype_t eCBType, nu_pdma_chn_cb_t psChnCb_Hijack)
{
    nu_pdma_chn_cb_t psChnCb_Current = RT_NULL;
    struct nu_pdma_chn_cb sChnCB_Tmp = { 0 };
    rt_base_t level;

    if (psChnCb_Hijack == RT_NULL)
    {
        goto exit_nu_pdma_callback_hijack;
    }

    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_callback_hijack;
    }

    switch (eCBType)
    {
    case eCBType_Event:
        psChnCb_Current = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_sCB_Event;
        break;
    case eCBType_Trigger:
        psChnCb_Current = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_sCB_Trigger;
        break;
    case eCBType_Disable:
        psChnCb_Current = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_sCB_Disable;
        break;
    default:
        goto exit_nu_pdma_callback_hijack;
    }

    level = rt_hw_interrupt_disable();
    /* Backup */
    sChnCB_Tmp.m_pfnCBHandler = psChnCb_Current->m_pfnCBHandler;
    sChnCB_Tmp.m_pvUserData = psChnCb_Current->m_pvUserData;

    /* Update */
    psChnCb_Current->m_pfnCBHandler = psChnCb_Hijack->m_pfnCBHandler;
    psChnCb_Current->m_pvUserData = psChnCb_Hijack->m_pvUserData;

    /* Restore */
    psChnCb_Hijack->m_pfnCBHandler = sChnCB_Tmp.m_pfnCBHandler;
    psChnCb_Hijack->m_pvUserData = sChnCB_Tmp.m_pvUserData;
    rt_hw_interrupt_enable(level);

exit_nu_pdma_callback_hijack:

    return sChnCB_Tmp.m_pfnCBHandler;
}

static int nu_pdma_non_transfer_count_get(int32_t i32ChannID)
{
    PDMA_T *PDMA = NU_PDMA_GET_BASE(i32ChannID);
    uint32_t ctl = PDMA->DSCT[NU_PDMA_GET_MOD_CHIDX(i32ChannID)].CTL;

    if ((ctl & PDMA_DSCT_CTL_OPMODE_Msk) == PDMA_OP_STOP)
    {
        return 0;
    }
    return (int)(((ctl & PDMA_DSCT_CTL_TXCNT_Msk) >> PDMA_DSCT_CTL_TXCNT_Pos) + 1U);
}

int nu_pdma_transferred_byte_get(int32_t i32ChannID, int32_t i32TriggerByteLen)
{
    int i32BitWidth = 0;
    int cur_txcnt = 0;
    int transferred = 0;
    PDMA_T *PDMA;

    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_transferred_byte_get;
    }

    PDMA = NU_PDMA_GET_BASE(i32ChannID);

    i32BitWidth = (int)(PDMA->DSCT[NU_PDMA_GET_MOD_CHIDX(i32ChannID)].CTL & PDMA_DSCT_CTL_TXWIDTH_Msk);
    i32BitWidth = (i32BitWidth == (int)PDMA_WIDTH_8) ? 1 : (i32BitWidth == (int)PDMA_WIDTH_16) ? 2
                                                       : (i32BitWidth == (int)PDMA_WIDTH_32)   ? 4
                                                                                               : 0;

    cur_txcnt = nu_pdma_non_transfer_count_get(i32ChannID);
    transferred = i32TriggerByteLen - (cur_txcnt * i32BitWidth);

    return (transferred < 0) ? 0 : transferred;

exit_nu_pdma_transferred_byte_get:

    return -1;
}

nu_pdma_memctrl_t nu_pdma_channel_memctrl_get(int i32ChannID)
{
    nu_pdma_memctrl_t eMemCtrl = eMemCtl_Undefined;

    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_channel_memctrl_get;
    }

    eMemCtrl = nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_spPeripCtl.m_eMemCtl;

exit_nu_pdma_channel_memctrl_get:

    return eMemCtrl;
}

rt_err_t nu_pdma_channel_memctrl_set(int i32ChannID, nu_pdma_memctrl_t eMemCtrl)
{
    rt_err_t ret = -RT_EINVAL;
    nu_pdma_chn_t *psPdmaChann;

    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_channel_memctrl_set;
    }
    else if ((eMemCtrl < eMemCtl_SrcFix_DstFix) || (eMemCtrl > eMemCtl_SrcInc_DstInc))
    {
        goto exit_nu_pdma_channel_memctrl_set;
    }

    psPdmaChann = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos];

    /* PDMA_MEM/SAR_FIX/BURST mode is not supported. */
    if ((psPdmaChann->m_spPeripCtl.m_u32Peripheral == PDMA_MEM) &&
        ((eMemCtrl == eMemCtl_SrcFix_DstInc) || (eMemCtrl == eMemCtl_SrcFix_DstFix)))
    {
        goto exit_nu_pdma_channel_memctrl_set;
    }

    psPdmaChann->m_spPeripCtl.m_eMemCtl = eMemCtrl;

    ret = RT_EOK;

exit_nu_pdma_channel_memctrl_set:

    return ret;
}

static void nu_pdma_channel_memctrl_fill(nu_pdma_memctrl_t eMemCtl, uint32_t *pu32SrcCtl, uint32_t *pu32DstCtl)
{
    switch ((int)eMemCtl)
    {
    case eMemCtl_SrcFix_DstFix:
        *pu32SrcCtl = PDMA_SAR_FIX;
        *pu32DstCtl = PDMA_DAR_FIX;
        break;
    case eMemCtl_SrcFix_DstInc:
        *pu32SrcCtl = PDMA_SAR_FIX;
        *pu32DstCtl = PDMA_DAR_INC;
        break;
    case eMemCtl_SrcInc_DstFix:
        *pu32SrcCtl = PDMA_SAR_INC;
        *pu32DstCtl = PDMA_DAR_FIX;
        break;
    case eMemCtl_SrcInc_DstInc:
        *pu32SrcCtl = PDMA_SAR_INC;
        *pu32DstCtl = PDMA_DAR_INC;
        break;
    default:
        break;
    }
}

/* This is for Scatter-gather DMA. */
rt_err_t nu_pdma_desc_setup(int i32ChannID, nu_pdma_desc_t dma_desc, uint32_t u32DataWidth, uint32_t u32AddrSrc,
                            uint32_t u32AddrDst, int32_t i32TransferCnt, nu_pdma_desc_t next, uint32_t u32BeSilent)
{
    nu_pdma_periph_ctl_t *psPeriphCtl = NULL;
    PDMA_T *PDMA = NULL;

    uint32_t u32SrcCtl = 0;
    uint32_t u32DstCtl = 0;

    rt_err_t ret = -RT_EINVAL;

    if (!dma_desc)
    {
        goto exit_nu_pdma_desc_setup;
    }
    else if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_desc_setup;
    }
    else if (!(u32DataWidth == 8 || u32DataWidth == 16 || u32DataWidth == 32))
    {
        goto exit_nu_pdma_desc_setup;
    }
    else if ((u32AddrSrc % (u32DataWidth / 8)) || (u32AddrDst % (u32DataWidth / 8)))
    {
        goto exit_nu_pdma_desc_setup;
    }
    else if ((i32TransferCnt <= 0) || ((rt_uint32_t)i32TransferCnt > NU_PDMA_MAX_TXCNT))
    {
        goto exit_nu_pdma_desc_setup;
    }

    PDMA = NU_PDMA_GET_BASE(i32ChannID);

    psPeriphCtl = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_spPeripCtl;

    nu_pdma_channel_memctrl_fill(psPeriphCtl->m_eMemCtl, &u32SrcCtl, &u32DstCtl);

    dma_desc->CTL = ((i32TransferCnt - 1) << PDMA_DSCT_CTL_TXCNT_Pos) |
                    ((u32DataWidth == 8) ? PDMA_WIDTH_8 : (u32DataWidth == 16) ? PDMA_WIDTH_16
                                                                               : PDMA_WIDTH_32) |
                    u32SrcCtl |
                    u32DstCtl |
                    PDMA_OP_BASIC;

    dma_desc->SA = u32AddrSrc;
    dma_desc->DA = u32AddrDst;
    dma_desc->NEXT = 0; /* Terminating node by default. */

    if (psPeriphCtl->m_u32Peripheral == PDMA_MEM)
    {
        /* For M2M transfer */
        dma_desc->CTL |= (PDMA_REQ_BURST | PDMA_BURST_32);
    }
    else
    {
        /* For P2M and M2P transfer */
        dma_desc->CTL |= (PDMA_REQ_SINGLE);
    }

    if (next)
    {
        /* Link to Next and modify to scatter-gather DMA mode. */
        dma_desc->CTL = (dma_desc->CTL & ~PDMA_DSCT_CTL_OPMODE_Msk) | PDMA_OP_SCATTER;
        dma_desc->NEXT = (uint32_t)next - (PDMA->SCATBA);
    }

    /* Be silent */
    if (u32BeSilent)
    {
        dma_desc->CTL |= PDMA_DSCT_CTL_TBINTDIS_Msk;
    }

    ret = RT_EOK;

exit_nu_pdma_desc_setup:

    return ret;
}

rt_err_t nu_pdma_sgtbls_allocate(nu_pdma_desc_t *ppsSgtbls, int num)
{
    int i;
    nu_pdma_desc_t psSgTblHead;

    if ((ppsSgtbls == RT_NULL) || (num <= 0))
    {
        return -RT_EINVAL;
    }

    psSgTblHead = (nu_pdma_desc_t)rt_malloc_align(RT_ALIGN(sizeof(DSCT_T) * (rt_size_t)num, 32), 32);
    if (psSgTblHead == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    rt_memset((void *)psSgTblHead, 0, sizeof(DSCT_T) * (rt_size_t)num);

    for (i = 0; i < num; i++)
    {
        ppsSgtbls[i] = &psSgTblHead[i];
    }

    return RT_EOK;
}

void nu_pdma_sgtbls_free(nu_pdma_desc_t *ppsSgtbls, int num)
{
    nu_pdma_desc_t psSgTblHead;

    (void)num;
    if (ppsSgtbls == RT_NULL)
    {
        return;
    }
    psSgTblHead = *ppsSgtbls;
    if (psSgTblHead != RT_NULL)
    {
        rt_free_align(psSgTblHead);
    }
}

static void _nu_pdma_transfer(int i32ChannID, uint32_t u32Peripheral, nu_pdma_desc_t head, uint32_t u32IdleTimeout_us)
{
    PDMA_T *PDMA = NU_PDMA_GET_BASE(i32ChannID);
    rt_uint32_t mod_ch = NU_PDMA_GET_MOD_CHIDX(i32ChannID);
    nu_pdma_chn_t *psPdmaChann = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos];
    rt_uint32_t u32ScatterEn = (head != &PDMA->DSCT[mod_ch]) ? 1U : 0U;

#if defined(RT_USING_CACHE)
    /* Writeback data in dcache to memory before transferring. */
    {
        static uint32_t bNonCacheAlignedWarning = 1;
        nu_pdma_desc_t next = head;
        while (next != RT_NULL)
        {
            uint32_t u32TxCnt = ((next->CTL & PDMA_DSCT_CTL_TXCNT_Msk) >> PDMA_DSCT_CTL_TXCNT_Pos) + 1U;
            uint32_t u32DataWidth = (1UL << ((next->CTL & PDMA_DSCT_CTL_TXWIDTH_Msk) >> PDMA_DSCT_CTL_TXWIDTH_Pos));
            uint32_t u32SrcCtl = (next->CTL & PDMA_DSCT_CTL_SAINC_Msk);
            uint32_t u32DstCtl = (next->CTL & PDMA_DSCT_CTL_DAINC_Msk);
            uint32_t u32FlushLen = u32TxCnt * u32DataWidth;

            /* Flush Src buffer into memory. */
            if (u32SrcCtl == PDMA_SAR_INC) /* for M2P, M2M */
            {
                rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)(next->SA), (int)(u32FlushLen));
            }

            /* Flush Dst buffer into memory. */
            if (u32DstCtl == PDMA_DAR_INC) /* for P2M, M2M */
            {
                rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)(next->DA), (int)(u32FlushLen));
            }

            /* Flush descriptor into memory */
            if (u32ScatterEn && !((rt_uint32_t)next & NONCACHEABLE))
            {
                rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)next, (int)(sizeof(DSCT_T)));
            }

            if (bNonCacheAlignedWarning)
            {
                if ((u32FlushLen & (CACHE_LINE_SIZE - 1)) ||
                    (next->SA & (CACHE_LINE_SIZE - 1)) ||
                    (next->DA & (CACHE_LINE_SIZE - 1)) ||
                    (u32ScatterEn && ((rt_uint32_t)next & (CACHE_LINE_SIZE - 1))))
                {
                    bNonCacheAlignedWarning = 0;
                    LOG_W("[PDMA-W]");
                }
            }

            if (next->NEXT != 0U)
            {
                next = (nu_pdma_desc_t)(PDMA->SCATBA + next->NEXT);
            }
            else
            {
                next = RT_NULL;
            }

            if (next == head)
            {
                break;
            }
        }
    }
#endif

    PDMA_DisableTimeout(PDMA, 1UL << mod_ch);

    PDMA_EnableInt(PDMA, mod_ch, PDMA_INT_TRANS_DONE);

    nu_pdma_timeout_set(i32ChannID, (int)u32IdleTimeout_us);

    /* Set scatter-gather mode and head */
    PDMA_SetTransferMode(PDMA,
                         mod_ch,
                         u32Peripheral,
                         u32ScatterEn,
                         u32ScatterEn ? ((uint32_t)head - PDMA->SCATBA) : 0U);

    /* If peripheral is M2M, trigger it. */
    if (u32Peripheral == PDMA_MEM)
    {
        PDMA_Trigger(PDMA, mod_ch);
    }
    else if (psPdmaChann->m_sCB_Trigger.m_pfnCBHandler)
    {
        psPdmaChann->m_sCB_Trigger.m_pfnCBHandler(psPdmaChann->m_sCB_Trigger.m_pvUserData, psPdmaChann->m_sCB_Trigger.m_u32Events);
    }
}

static void _nu_pdma_free_sgtbls(nu_pdma_chn_t *psPdmaChann)
{
    if (psPdmaChann->m_ppsSgtbl)
    {
        nu_pdma_sgtbls_free(psPdmaChann->m_ppsSgtbl, (int)psPdmaChann->m_u32WantedSGTblNum);
        rt_free_align((void *)psPdmaChann->m_ppsSgtbl);
        psPdmaChann->m_ppsSgtbl = RT_NULL;
        psPdmaChann->m_u32WantedSGTblNum = 0;
    }
}

static rt_err_t _nu_pdma_transfer_chain(int i32ChannID, uint32_t u32DataWidth, uint32_t u32AddrSrc, uint32_t u32AddrDst, uint32_t u32TransferCnt, uint32_t u32IdleTimeout_us)
{
    rt_uint32_t i = 0;
    rt_err_t ret = -RT_ERROR;
    nu_pdma_periph_ctl_t *psPeriphCtl = RT_NULL;
    nu_pdma_chn_t *psPdmaChann = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos];

    nu_pdma_memctrl_t eMemCtl = nu_pdma_channel_memctrl_get(i32ChannID);

    rt_uint32_t u32Offset = 0;
    rt_uint32_t u32TxCnt = 0;
    rt_uint32_t u32Needed = (u32TransferCnt + NU_PDMA_MAX_TXCNT - 1U) / NU_PDMA_MAX_TXCNT;

    psPeriphCtl = &psPdmaChann->m_spPeripCtl;

    if (psPdmaChann->m_u32WantedSGTblNum != u32Needed)
    {
        if (psPdmaChann->m_u32WantedSGTblNum > 0)
        {
            _nu_pdma_free_sgtbls(psPdmaChann);
        }

        psPdmaChann->m_ppsSgtbl = (nu_pdma_desc_t *)rt_malloc_align(sizeof(nu_pdma_desc_t) * u32Needed, 4);
        if (!psPdmaChann->m_ppsSgtbl)
        {
            ret = -RT_ENOMEM;
            goto exit__nu_pdma_transfer_chain;
        }
        rt_memset(psPdmaChann->m_ppsSgtbl, 0, sizeof(nu_pdma_desc_t) * u32Needed);
        psPdmaChann->m_u32WantedSGTblNum = u32Needed;

        ret = nu_pdma_sgtbls_allocate(psPdmaChann->m_ppsSgtbl, (int)psPdmaChann->m_u32WantedSGTblNum);
        if (ret != RT_EOK)
        {
            goto exit__nu_pdma_transfer_chain;
        }
    }

    for (i = 0; i < psPdmaChann->m_u32WantedSGTblNum; i++)
    {
        u32TxCnt = (u32TransferCnt > NU_PDMA_MAX_TXCNT) ? NU_PDMA_MAX_TXCNT : u32TransferCnt;

        ret = nu_pdma_desc_setup(i32ChannID,
                                 psPdmaChann->m_ppsSgtbl[i],
                                 u32DataWidth,
                                 (eMemCtl & 0x2ul) ? u32AddrSrc + u32Offset : u32AddrSrc, /* Src address is Inc or not. */
                                 (eMemCtl & 0x1ul) ? u32AddrDst + u32Offset : u32AddrDst, /* Dst address is Inc or not. */
                                 (int32_t)u32TxCnt,
                                 ((i + 1U) == psPdmaChann->m_u32WantedSGTblNum) ? RT_NULL : psPdmaChann->m_ppsSgtbl[i + 1U],
                                 ((i + 1U) == psPdmaChann->m_u32WantedSGTblNum) ? 0U : 1U); /* Silent, w/o TD interrupt */

        if (ret != RT_EOK)
        {
            goto exit__nu_pdma_transfer_chain;
        }

        u32TransferCnt -= u32TxCnt;
        u32Offset += (u32TxCnt * u32DataWidth / 8U);
    }

    _nu_pdma_transfer(i32ChannID, psPeriphCtl->m_u32Peripheral, psPdmaChann->m_ppsSgtbl[0], u32IdleTimeout_us);

    ret = RT_EOK;

    return ret;

exit__nu_pdma_transfer_chain:

    _nu_pdma_free_sgtbls(psPdmaChann);

    return ret;
}

rt_err_t nu_pdma_transfer(int i32ChannID, uint32_t u32DataWidth, uint32_t u32AddrSrc, uint32_t u32AddrDst, uint32_t u32TransferCnt, uint32_t u32IdleTimeout_us)
{
    rt_err_t ret = -RT_EINVAL;
    PDMA_T *PDMA;
    nu_pdma_desc_t head;
    nu_pdma_chn_t *psPdmaChann;
    nu_pdma_periph_ctl_t *psPeriphCtl = RT_NULL;

    if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_transfer;
    }
    else if (!u32TransferCnt)
    {
        goto exit_nu_pdma_transfer;
    }
    else if (u32TransferCnt > NU_PDMA_MAX_TXCNT)
    {
        return _nu_pdma_transfer_chain(i32ChannID, u32DataWidth, u32AddrSrc, u32AddrDst, u32TransferCnt, u32IdleTimeout_us);
    }

    PDMA = NU_PDMA_GET_BASE(i32ChannID);
    psPdmaChann = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos];
    psPeriphCtl = &psPdmaChann->m_spPeripCtl;

    head = &PDMA->DSCT[NU_PDMA_GET_MOD_CHIDX(i32ChannID)];

    ret = nu_pdma_desc_setup(i32ChannID,
                             head,
                             u32DataWidth,
                             u32AddrSrc,
                             u32AddrDst,
                             (int32_t)u32TransferCnt,
                             RT_NULL,
                             0);
    if (ret != RT_EOK)
    {
        goto exit_nu_pdma_transfer;
    }

    _nu_pdma_transfer(i32ChannID, psPeriphCtl->m_u32Peripheral, head, u32IdleTimeout_us);

    ret = RT_EOK;

exit_nu_pdma_transfer:

    return ret;
}

rt_err_t nu_pdma_sg_transfer(int i32ChannID, nu_pdma_desc_t head, uint32_t u32IdleTimeout_us)
{
    rt_err_t ret = -RT_EINVAL;
    nu_pdma_periph_ctl_t *psPeriphCtl = RT_NULL;

    if (!head)
    {
        goto exit_nu_pdma_sg_transfer;
    }
    else if (!nu_pdma_ch_valid(i32ChannID))
    {
        goto exit_nu_pdma_sg_transfer;
    }

    psPeriphCtl = &nu_pdma_chn_arr[i32ChannID - NU_PDMA_CH_Pos].m_spPeripCtl;

    _nu_pdma_transfer(i32ChannID, psPeriphCtl->m_u32Peripheral, head, u32IdleTimeout_us);

    ret = RT_EOK;

exit_nu_pdma_sg_transfer:

    return ret;
}

#if defined(CONFIG_PDMA_WORKQUEUE)

#define NU_PDMA_WORKQUEUE_THREAD_NAME "pdma_wk"
#define NU_PDMA_WORKQUEUE_THREAD_SIZE 4096
#define NU_PDMA_WORKQUEUE_THREAD_PRIO 5

static struct rt_workqueue *pdma_workqueue = RT_NULL;

static void nu_pdma_workqueue_fun(struct rt_work *work, void *work_data)
{
    nu_pdma_chn_cb_t psChnCb = (nu_pdma_chn_cb_t)work_data;

    (void)work;
    switch (psChnCb->m_eCBType)
    {
    case eCBType_Event:
    case eCBType_Trigger:
    case eCBType_Disable:
        if (psChnCb->m_pfnCBHandler)
        {
            psChnCb->m_pfnCBHandler(psChnCb->m_pvUserData, psChnCb->m_u32Events);
        }
        break;

    default:
        break;
    }
}

static rt_err_t nu_pdma_workqueue_dowork(nu_pdma_chn_cb_t chn_cb)
{
    if (pdma_workqueue == RT_NULL)
    {
        return -RT_ERROR;
    }

    return rt_workqueue_dowork(pdma_workqueue, &chn_cb->work);
}

static int nu_pdma_workqueue_init(void)
{
    static rt_int8_t _init_flag = 0;

    if (_init_flag == 0)
    {
        pdma_workqueue = rt_workqueue_create(NU_PDMA_WORKQUEUE_THREAD_NAME,
                                             NU_PDMA_WORKQUEUE_THREAD_SIZE,
                                             NU_PDMA_WORKQUEUE_THREAD_PRIO);
        if (pdma_workqueue == RT_NULL)
        {
            LOG_E("F:%s L:%d pdma work queue create failed", __FUNCTION__, __LINE__);
            return -1;
        }

        _init_flag = 1;
    }

    return 0;
}
INIT_PREV_EXPORT(nu_pdma_workqueue_init);
#endif

static void nu_pdma_isr(int vector, void *pvdata)
{
    int i;
    PDMA_T *PDMA = (void *)pvdata;

    uint32_t intsts = PDMA_GET_INT_STATUS(PDMA);
    uint32_t abtsts = PDMA_GET_ABORT_STS(PDMA);
    uint32_t tdsts = PDMA_GET_TD_STS(PDMA);
    uint32_t unalignsts = PDMA_GET_ALIGN_STS(PDMA);
    uint32_t reqto = intsts & PDMA_INTSTS_REQTOFn_Msk;
    uint32_t reqto_ch = (reqto >> PDMA_INTSTS_REQTOF0_Pos);

    int allch_sts = (reqto_ch | tdsts | abtsts | unalignsts);

    // Abort
    if (intsts & PDMA_INTSTS_ABTIF_Msk)
    {
        // Clear all Abort flags
        PDMA_CLR_ABORT_FLAG(PDMA, abtsts);
    }

    // Transfer done
    if (intsts & PDMA_INTSTS_TDIF_Msk)
    {
        // Clear all transfer done flags
        PDMA_CLR_TD_FLAG(PDMA, tdsts);
    }

    // Unaligned
    if (intsts & PDMA_INTSTS_ALIGNF_Msk)
    {
        // Clear all Unaligned flags
        PDMA_CLR_ALIGN_FLAG(PDMA, unalignsts);
    }

    // Timeout
    if (reqto)
    {
        // Clear all Timeout flags
        PDMA->INTSTS = reqto;
    }

    // Find the position of first '1' in allch_sts.
    while ((i = nu_ctz(allch_sts)) != 32)
    {
        int j = i;
        uint32_t ch_mask = (1UL << i);

        if (PDMA == PDMA1)
        {
            j += (int)PDMA_CH_MAX;
        }

        if (nu_pdma_ch_valid(j))
        {
            int ch_event = 0;
            nu_pdma_chn_t *dma_chn = nu_pdma_chn_arr + j - NU_PDMA_CH_Pos;

            if (dma_chn->m_sCB_Event.m_pfnCBHandler)
            {
                if (abtsts & ch_mask)
                {
                    ch_event |= NU_PDMA_EVENT_ABORT;
                }

                if (tdsts & ch_mask)
                {
                    ch_event |= NU_PDMA_EVENT_TRANSFER_DONE;
                }

                if (unalignsts & ch_mask)
                {
                    ch_event |= NU_PDMA_EVENT_ALIGNMENT;
                }

                if (reqto_ch & ch_mask)
                {
                    PDMA_DisableTimeout(PDMA, ch_mask);
                    ch_event |= NU_PDMA_EVENT_TIMEOUT;
                }

#if defined(CONFIG_PDMA_WORKQUEUE)
                if (dma_chn->m_sCB_Disable.m_pfnCBHandler)
                {
                    dma_chn->m_sCB_Disable.m_u32Events = 0;

                    if (dma_chn->m_sCB_Disable.m_bUseWQT)
                    {
                        nu_pdma_workqueue_dowork(&dma_chn->m_sCB_Disable);
                    }
                    else
                    {
                        dma_chn->m_sCB_Disable.m_pfnCBHandler(dma_chn->m_sCB_Disable.m_pvUserData, dma_chn->m_sCB_Disable.m_u32Events);
                    }
                }

                if (dma_chn->m_u32EventFilter & ch_event)
                {
                    dma_chn->m_sCB_Event.m_u32Events = ch_event;

                    if (dma_chn->m_sCB_Event.m_bUseWQT)
                    {
                        nu_pdma_workqueue_dowork(&dma_chn->m_sCB_Event);
                    }
                    else
                    {
                        dma_chn->m_sCB_Event.m_pfnCBHandler(dma_chn->m_sCB_Event.m_pvUserData, dma_chn->m_sCB_Event.m_u32Events);
                    }
                }
#else
                if (dma_chn->m_sCB_Disable.m_pfnCBHandler)
                {
                    dma_chn->m_sCB_Disable.m_pfnCBHandler(dma_chn->m_sCB_Disable.m_pvUserData, dma_chn->m_sCB_Disable.m_u32Events);
                }

                if (dma_chn->m_u32EventFilter & ch_event)
                {
                    dma_chn->m_sCB_Event.m_pfnCBHandler(dma_chn->m_sCB_Event.m_pvUserData, ch_event);
                }
#endif

                if (reqto_ch & ch_mask)
                {
                    nu_pdma_timeout_set(j, nu_pdma_chn_arr[j - NU_PDMA_CH_Pos].m_u32IdleTimeout_us);
                }

            } //if(dma_chn->handler)

        } //if (nu_pdma_chn_mask & ch_mask)

        // Clear the served bit.
        allch_sts &= ~ch_mask;

    } //while
}

static void nu_pdma_memfun_actor_init(void)
{
    int i = 0;
    nu_pdma_init();
    for (i = 0; i < NU_PDMA_MEMFUN_ACTOR_MAX; i++)
    {
        rt_memset(&nu_pdma_memfun_actor_arr[i], 0, sizeof(struct nu_pdma_memfun_actor));
        if (-(RT_ERROR) != (nu_pdma_memfun_actor_arr[i].m_i32ChannID = nu_pdma_channel_allocate(PDMA_MEM)))
        {
            nu_pdma_memfun_actor_arr[i].m_psSemMemFun = rt_sem_create("memactor_sem", 0, RT_IPC_FLAG_FIFO);
        }
        else
        {
            break;
        }
    }
    if (i)
    {
        nu_pdma_memfun_actor_maxnum = i;
        nu_pdma_memfun_actor_mask = ~(((1 << i) - 1));

        nu_pdma_memfun_actor_pool_sem = rt_sem_create("mempool_sem", nu_pdma_memfun_actor_maxnum, RT_IPC_FLAG_FIFO);
        RT_ASSERT(nu_pdma_memfun_actor_pool_sem != RT_NULL);

        nu_pdma_memfun_actor_pool_lock = rt_mutex_create("mempool_lock", RT_IPC_FLAG_PRIO);
        RT_ASSERT(nu_pdma_memfun_actor_pool_lock != RT_NULL);
    }
}

static void nu_pdma_memfun_cb(void *pvUserData, uint32_t u32Events)
{
    rt_err_t result = RT_EOK;

    nu_pdma_memfun_actor_t psMemFunActor = (nu_pdma_memfun_actor_t)pvUserData;
    psMemFunActor->m_u32Result = u32Events;

    result = rt_sem_release(psMemFunActor->m_psSemMemFun);
    RT_ASSERT(result == RT_EOK);
}

static int nu_pdma_memfun_employ(void)
{
    int idx = -1;
    rt_err_t result = RT_EOK;

    /* Headhunter */
    if (nu_pdma_memfun_actor_pool_sem &&
        ((result = rt_sem_take(nu_pdma_memfun_actor_pool_sem, RT_WAITING_FOREVER)) == RT_EOK))
    {
        result = rt_mutex_take(nu_pdma_memfun_actor_pool_lock, RT_WAITING_FOREVER);
        RT_ASSERT(result == RT_EOK);

        /* Find the position of first '0' in nu_pdma_memfun_actor_mask. */
        idx = nu_cto(nu_pdma_memfun_actor_mask);
        if (idx != 32)
        {
            nu_pdma_memfun_actor_mask |= (1 << idx);
        }
        else
        {
            idx = -1;
        }
        result = rt_mutex_release(nu_pdma_memfun_actor_pool_lock);
        RT_ASSERT(result == RT_EOK);
    }

    return idx;
}

static rt_ssize_t nu_pdma_memfun(void *dest, void *src, uint32_t u32DataWidth, unsigned int u32TransferCnt, nu_pdma_memctrl_t eMemCtl)
{
    nu_pdma_memfun_actor_t psMemFunActor = RT_NULL;
    struct nu_pdma_chn_cb sChnCB = { 0 };
    rt_err_t result = -RT_ERROR;

    int idx;
    rt_size_t ret = 0;

    /* Employ actor */
    idx = nu_pdma_memfun_employ();
    if (idx < 0)
    {
        return 0;
    }

    psMemFunActor = &nu_pdma_memfun_actor_arr[idx];

    /* Set PDMA memory control to eMemCtl. */
    if (nu_pdma_channel_memctrl_set(psMemFunActor->m_i32ChannID, eMemCtl) != RT_EOK)
    {
        goto release_actor;
    }

    /* Register ISR callback function */
    sChnCB.m_eCBType = eCBType_Event;
    sChnCB.m_pfnCBHandler = nu_pdma_memfun_cb;
    sChnCB.m_pvUserData = (void *)psMemFunActor;

    nu_pdma_filtering_set(psMemFunActor->m_i32ChannID, NU_PDMA_EVENT_ABORT | NU_PDMA_EVENT_TRANSFER_DONE);
    nu_pdma_callback_register(psMemFunActor->m_i32ChannID, &sChnCB);

    psMemFunActor->m_u32Result = 0;

    /* Trigger it */
    result = nu_pdma_transfer(psMemFunActor->m_i32ChannID,
                              u32DataWidth,
                              (uint32_t)src,
                              (uint32_t)dest,
                              u32TransferCnt,
                              0);
    if (result != RT_EOK)
    {
        goto release_actor;
    }

    /* Wait it done. */
    result = rt_sem_take(psMemFunActor->m_psSemMemFun, RT_WAITING_FOREVER);
    RT_ASSERT(result == RT_EOK);

    /* Give result if get NU_PDMA_EVENT_TRANSFER_DONE. */
    if (psMemFunActor->m_u32Result & NU_PDMA_EVENT_TRANSFER_DONE)
    {
        ret += u32TransferCnt;
    }
    else
    {
        ret += (u32TransferCnt - (rt_size_t)nu_pdma_non_transfer_count_get(psMemFunActor->m_i32ChannID));
    }

#if defined(RT_USING_CACHE)
    if ((eMemCtl == eMemCtl_SrcInc_DstInc) || (eMemCtl == eMemCtl_SrcFix_DstInc))
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, dest, (int)(ret * (u32DataWidth / 8U)));
    }
#endif

    /* Terminate it if get ABORT event */
    if (psMemFunActor->m_u32Result & NU_PDMA_EVENT_ABORT)
    {
        nu_pdma_channel_terminate(psMemFunActor->m_i32ChannID);
    }

release_actor:
    result = rt_mutex_take(nu_pdma_memfun_actor_pool_lock, RT_WAITING_FOREVER);
    RT_ASSERT(result == RT_EOK);

    nu_pdma_memfun_actor_mask &= ~(1UL << idx);

    result = rt_mutex_release(nu_pdma_memfun_actor_pool_lock);
    RT_ASSERT(result == RT_EOK);

    /* Fire actor */
    result = rt_sem_release(nu_pdma_memfun_actor_pool_sem);
    RT_ASSERT(result == RT_EOK);

    return (rt_ssize_t)ret;
}

rt_size_t nu_pdma_mempush(void *dest, void *src, uint32_t data_width, unsigned int transfer_count)
{
    if (data_width == 8 || data_width == 16 || data_width == 32)
    {
        return nu_pdma_memfun(dest, src, data_width, transfer_count, eMemCtl_SrcInc_DstFix);
    }
    return 0;
}

void *nu_pdma_memcpy(void *dest, void *src, unsigned int count)
{
    int i = 0;
    uint32_t u32Offset = 0;
    uint32_t u32Remaining = count;

    for (i = 4; (i > 0) && (u32Remaining > 0); i >>= 1)
    {
        uint32_t u32src = (uint32_t)src + u32Offset;
        uint32_t u32dest = (uint32_t)dest + u32Offset;

        if (((u32src % i) == (u32dest % i)) &&
            ((u32src % i) == 0) &&
            (RT_ALIGN_DOWN(u32Remaining, i) >= i))
        {
            uint32_t u32TXCnt = u32Remaining / i;
            if (u32TXCnt != nu_pdma_memfun((void *)u32dest, (void *)u32src, i * 8, u32TXCnt, eMemCtl_SrcInc_DstInc))
            {
                goto exit_nu_pdma_memcpy;
            }

            u32Offset += (u32TXCnt * i);
            u32Remaining -= (u32TXCnt * i);
        }
    }

    if (count == u32Offset)
    {
        return dest;
    }

exit_nu_pdma_memcpy:

    return NULL;
}

/**
 * PDMA memfun actor initialization
 */
static int rt_hw_pdma_memfun_init(void)
{
    nu_pdma_memfun_actor_init();
    return 0;
}
INIT_DEVICE_EXPORT(rt_hw_pdma_memfun_init);
