/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_GMAC)

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_sys.h"
#include "synopGMAC_Host.h"

#include <rtthread.h>
#include <rtdevice.h>
#include <netif/ethernetif.h>
#include <netif/etharp.h>
#include <lwip/sys.h>
#include <lwip/icmp.h>
#include "lwipopts.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.gmac"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#if defined(NU_GMAC_DEBUG)
    #define NU_GMAC_TRACE       rt_kprintf
#else
    #define NU_GMAC_TRACE(...)
#endif

#if defined(RT_USING_CACHE)
#define invalidate_cpu_cache(addr, len)     rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, (void *)(addr), (int)(len))
#define flush_cpu_cache(addr, size)         rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, (void *)(addr), (int)(size))
#define flush_inv_cpu_cache(addr, size)     rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)(addr), (int)(size))
#else
#define invalidate_cpu_cache(addr, len)     do { } while (0)
#define flush_cpu_cache(addr, size)         do { } while (0)
#define flush_inv_cpu_cache(addr, size)     do { } while (0)
#endif
#define cache_line_size()                   nu_cpu_dcache_line_size()

/* Types / Structures ---------------------------------------------------------*/
enum
{
    GMAC_START = -1,
#if defined(BSP_USING_GMAC0)
    GMAC0_IDX,
#endif
#if defined(BSP_USING_GMAC1)
    GMAC1_IDX,
#endif
    GMAC_CNT
};

struct nu_gmac
{
    struct eth_device        eth;
    char                    *name;
    GMAC_T                  *base;
    IRQn_Type                irqn;
    rt_timer_t               link_timer;
    rt_uint8_t               mac_addr[8];
    synopGMACNetworkAdapter *adapter;
};
typedef struct nu_gmac *nu_gmac_t;

/* Static Function Prototypes ------------------------------------------------*/
static int nu_gmac_mdio_read(void *adapter, int addr, int reg);
static void nu_gmac_mdio_write(void *adapter, int addr, int reg, int data);
static s32 nu_gmac_check_phy_init(synopGMACNetworkAdapter *adapter);
static struct pbuf *nu_gmac_rx(rt_device_t device);
static void nu_gmac_isr(int irqno, void *param);
static rt_err_t nu_gmac_init(rt_device_t device);
static rt_err_t nu_gmac_open(rt_device_t dev, rt_uint16_t oflag);
static rt_err_t nu_gmac_close(rt_device_t dev);
static rt_ssize_t nu_gmac_read(rt_device_t dev, rt_off_t pos, void *buffer, rt_size_t size);
static rt_ssize_t nu_gmac_write(rt_device_t dev, rt_off_t pos, const void *buffer, rt_size_t size);
static rt_err_t nu_gmac_control(rt_device_t device, int cmd, void *args);

/* Static Variables ----------------------------------------------------------*/
static struct nu_gmac nu_gmac_arr[] =
{
#if defined(BSP_USING_GMAC0)
    {
        .name            =  "e0",
        .base            =  GMAC0,
        .irqn            =  GMAC0RX_IRQn,
    },
#endif
#if defined(BSP_USING_GMAC1)
    {
        .name            =  "e1",
        .base            =  GMAC1,
        .irqn            =  GMAC1RX_IRQn,
    },
#endif
};

#if defined(RT_USING_DEVICE_OPS)
static const struct rt_device_ops gmac_ops =
{
    .init    = nu_gmac_init,
    .open    = nu_gmac_open,
    .close   = nu_gmac_close,
    .read    = nu_gmac_read,
    .write   = nu_gmac_write,
    .control = nu_gmac_control,
};
#endif

/* Functions Implementation --------------------------------------------------*/

void nu_gmac_pkt_dump(const char *msg, const struct pbuf *p)
{
    rt_uint32_t i;
    rt_uint8_t *ptr = p->payload;

    RT_UNUSED(msg);
    RT_UNUSED(ptr);
    NU_GMAC_TRACE("%s %d byte\n", msg, p->tot_len);

    for (i = 0; i < p->tot_len; i++)
    {
        if ((i % 8) == 0)
        {
            NU_GMAC_TRACE("  ");
        }
        if ((i % 16) == 0)
        {
            NU_GMAC_TRACE("\r\n");
        }
        NU_GMAC_TRACE("%02x ", *ptr);
        ptr++;
    }
    NU_GMAC_TRACE("\n\n");
}

static int nu_gmac_mdio_read(void *adapter, int addr, int reg)
{
    synopGMACdevice *gmacdev = ((synopGMACNetworkAdapter *)adapter)->m_gmacdev;
    u16 data;
    synopGMAC_read_phy_reg(gmacdev->MacBase, addr, reg, &data);
    return data;
}

static void nu_gmac_mdio_write(void *adapter, int addr, int reg, int data)
{
    synopGMACdevice *gmacdev = ((synopGMACNetworkAdapter *)adapter)->m_gmacdev;
    synopGMAC_write_phy_reg(gmacdev->MacBase, addr, reg, data);
}

static s32 nu_gmac_check_phy_init(synopGMACNetworkAdapter *adapter)
{
    struct ethtool_cmd cmd;
    synopGMACdevice *gmacdev = adapter->m_gmacdev;

    if (!mii_link_ok(&adapter->m_mii))
    {
        gmacdev->DuplexMode = FULLDUPLEX;
        gmacdev->Speed      = SPEED100;
        return 0;
    }
    else
    {
        mii_ethtool_gset(&adapter->m_mii, &cmd);
        gmacdev->DuplexMode = (cmd.duplex == DUPLEX_FULL)  ? FULLDUPLEX : HALFDUPLEX ;
        if (cmd.speed == SPEED_1000)
            gmacdev->Speed = SPEED1000;
        else if (cmd.speed == SPEED_100)
            gmacdev->Speed = SPEED100;
        else
            gmacdev->Speed = SPEED10;
    }

    return gmacdev->Speed | (gmacdev->DuplexMode << 4);
}

static struct pbuf *nu_gmac_rx(rt_device_t device)
{
    nu_gmac_t psNuGMAC = (nu_gmac_t)device;
    synopGMACNetworkAdapter *adapter;
    synopGMACdevice *gmacdev;
    PKT_FRAME_T *psPktFrame = RT_NULL;
    struct pbuf *pbuf = RT_NULL;
    s32 s32PktLen;

    RT_ASSERT(psNuGMAC != RT_NULL);
    adapter = psNuGMAC->adapter;
    RT_ASSERT(adapter != RT_NULL);
    gmacdev = (synopGMACdevice *)adapter->m_gmacdev;
    RT_ASSERT(gmacdev != RT_NULL);

    while ((s32PktLen = synop_handle_received_data(gmacdev, &psPktFrame)) > 0)
    {
        invalidate_cpu_cache(psPktFrame, PKT_FRAME_BUF_SIZE);
        pbuf = pbuf_alloc(PBUF_RAW, (u16_t)s32PktLen, PBUF_POOL);
        if (pbuf != RT_NULL)
        {
            pbuf_take(pbuf, psPktFrame, (u16_t)s32PktLen);
        }

        /* Invalidate full frame buffer before returning ownership to GMAC DMA. */
        invalidate_cpu_cache(psPktFrame, PKT_FRAME_BUF_SIZE);
        synopGMAC_set_rx_qptr(gmacdev,
                              (u32)VA2PA(psPktFrame),
                              PKT_FRAME_BUF_SIZE,
                              0);
        synopGMAC_resume_dma_rx(gmacdev);

        if (pbuf != RT_NULL)
        {
            return pbuf;
        }
    }

    synopGMAC_enable_interrupt(gmacdev, DmaIntEnable);
    return RT_NULL;
}

static void nu_gmac_isr(int irqno, void *param)
{
    nu_gmac_t psNuGMAC = (nu_gmac_t)param;

    synopGMACNetworkAdapter *adapter = psNuGMAC->adapter;
    synopGMACdevice *gmacdev = (synopGMACdevice *)adapter->m_gmacdev;

    u32 interrupt, dma_status_reg;
    s32 status;
    u32 u32GmacIntSts;

    RT_UNUSED(irqno);

    // Check GMAC interrupt
    u32GmacIntSts = synopGMACReadReg(gmacdev->MacBase, GmacInterruptStatus);
    if (u32GmacIntSts & GmacTSIntSts)
    {
        gmacdev->synopGMACNetStats.ts_int = 1;
        status = synopGMACReadReg(gmacdev->MacBase, GmacTSStatus);
        if (!(status & (1 << 1)))
        {
            NU_GMAC_TRACE("TS alarm flag not set?\n");
        }
        else
        {
            NU_GMAC_TRACE("TS alarm!\n");
        }
    }
    synopGMACWriteReg(gmacdev->MacBase, GmacInterruptStatus, u32GmacIntSts);


    dma_status_reg = synopGMACReadReg(gmacdev->DmaBase, DmaStatus);
    if (dma_status_reg == 0)
    {
        NU_GMAC_TRACE("dma_status ==0\n");
        return;
    }

    if (dma_status_reg & GmacPmtIntr)
    {
        NU_GMAC_TRACE("%s:: Interrupt due to PMT module", psNuGMAC->name);
        synopGMAC_powerup_mac(gmacdev);
    }

    if (dma_status_reg & GmacLineIntfIntr)
    {
        NU_GMAC_TRACE("%s: GMAC status reg is %08x mask is %08x\n",
                      psNuGMAC->name,
                      synopGMACReadReg(gmacdev->MacBase, GmacInterruptStatus),
                      synopGMACReadReg(gmacdev->MacBase, GmacInterruptMask));

        if (synopGMACReadReg(gmacdev->MacBase, GmacInterruptStatus) & GmacRgmiiIntSts)
        {
            NU_GMAC_TRACE("%s: GMAC RGMII status is %08x\n",
                          psNuGMAC->name,
                          synopGMACReadReg(gmacdev->MacBase, GmacRgmiiCtrlSts));
            synopGMACReadReg(gmacdev->MacBase, GmacRgmiiCtrlSts);
        }
    }

    /* DMA status */
    interrupt = synopGMAC_get_interrupt_type(gmacdev);
    if (interrupt & synopGMACDmaError)
    {
        NU_GMAC_TRACE("%s: 0x%08x@%08x\n", psNuGMAC->name, interrupt, dma_status_reg);
        NU_GMAC_TRACE("%s::Fatal Bus Error Interrupt Seen\n", psNuGMAC->name);
        synopGMAC_disable_dma_tx(gmacdev);
        synopGMAC_disable_dma_rx(gmacdev);

        synopGMAC_take_desc_ownership_tx(gmacdev);
        synopGMAC_take_desc_ownership_rx(gmacdev);

        synopGMAC_init_tx_rx_desc_queue(gmacdev);

        synopGMAC_reset(gmacdev);

        synopGMAC_set_mac_addr(gmacdev, GmacAddr0High, GmacAddr0Low, &psNuGMAC->mac_addr[0]);
        synopGMAC_dma_bus_mode_init(gmacdev, DmaBurstLength32 | DmaDescriptorSkip0/*DmaDescriptorSkip2*/ | DmaDescriptor8Words);
        synopGMAC_dma_control_init(gmacdev, DmaStoreAndForward | DmaTxSecondFrame | DmaRxThreshCtrl128);
        synopGMAC_init_rx_desc_base(gmacdev);
        synopGMAC_init_tx_desc_base(gmacdev);
        synopGMAC_mac_init(gmacdev);
        synopGMAC_enable_dma_rx(gmacdev);
        synopGMAC_enable_dma_tx(gmacdev);
    }

    if ((interrupt & synopGMACDmaRxNormal) ||
            (interrupt & synopGMACDmaRxAbnormal))
    {
        synopGMAC_disable_interrupt(gmacdev, DmaIntRxNormMask | DmaIntRxAbnMask);

        if (interrupt & synopGMACDmaRxAbnormal)
        {
            NU_GMAC_TRACE("%s: 0x%08x@%08x\n", psNuGMAC->name, interrupt, dma_status_reg);
            NU_GMAC_TRACE("%s::Abnormal Rx Interrupt Seen %08x\n", psNuGMAC->name, dma_status_reg);
            if (gmacdev->GMAC_Power_down == 0)
            {
                gmacdev->synopGMACNetStats.rx_over_errors++;
            }
        }

        eth_device_ready(&psNuGMAC->eth);
    }

    if (interrupt & synopGMACDmaRxStopped)
    {
        NU_GMAC_TRACE("%s: 0x%08x@%08x\n", psNuGMAC->name, interrupt, dma_status_reg);
        NU_GMAC_TRACE("%s::Receiver stopped seeing Rx interrupts\n", psNuGMAC->name); //Receiver gone in to stopped state
        if (gmacdev->GMAC_Power_down == 0)   // If Mac is not in powerdown
        {
            gmacdev->synopGMACNetStats.rx_over_errors++;
            synopGMAC_enable_dma_rx(gmacdev);
        }
    }

    //if (interrupt & synopGMACDmaTxNormal)
    //{
    //NU_GMAC_TRACE("%s::Finished Normal Transmission\n", psNuGMAC->name);
    //synop_handle_transmit_over(gmacdev);//Do whatever you want after the transmission is over
    //}

    if (interrupt & synopGMACDmaTxAbnormal)
    {
        NU_GMAC_TRACE("%s: 0x%08x@%08x\n", psNuGMAC->name, interrupt, dma_status_reg);
        NU_GMAC_TRACE("%s::Abnormal Tx Interrupt Seen\n", psNuGMAC->name);
        //if (gmacdev->GMAC_Power_down == 0)   // If Mac is not in powerdown
        //{
        //synop_handle_transmit_over(gmacdev);
        //}
    }

    if (interrupt & synopGMACDmaTxStopped)
    {
        NU_GMAC_TRACE("%s: 0x%08x@%08x\n", psNuGMAC->name, interrupt, dma_status_reg);
        NU_GMAC_TRACE("%s::Transmitter stopped sending the packets\n", psNuGMAC->name);
        if (gmacdev->GMAC_Power_down == 0)    // If Mac is not in powerdown
        {
            synopGMAC_disable_dma_tx(gmacdev);
            synopGMAC_take_desc_ownership_tx(gmacdev);
            synopGMAC_enable_dma_tx(gmacdev);
            NU_GMAC_TRACE("%s::Transmission Resumed\n", psNuGMAC->name);
        }
    }
}

static void nu_phy_monitor(void *pvData)
{
    nu_gmac_t psNuGMAC = (nu_gmac_t)pvData;
    synopGMACNetworkAdapter *adapter = psNuGMAC->adapter;
    synopGMACdevice         *gmacdev = adapter->m_gmacdev;

    LOG_D("Create %s link monitor timer.", psNuGMAC->name);
    while (1)
    {
        if (!mii_link_ok(&adapter->m_mii))
        {
            if (gmacdev->LinkState)
            {
                eth_device_linkchange(&psNuGMAC->eth, RT_FALSE);
                LOG_I("%s: No Link", psNuGMAC->name);
            }
            gmacdev->DuplexMode = 0;
            gmacdev->Speed = 0;
            gmacdev->LoopBackMode = 0;
            gmacdev->LinkState = 0;
        }
        else
        {
            s32 data = nu_gmac_check_phy_init(adapter);
            if (gmacdev->LinkState != (u32)data)
            {
                synopGMAC_mac_init(gmacdev);
                LOG_I("Link is up in %s mode", (gmacdev->DuplexMode == FULLDUPLEX) ? "FULL DUPLEX" : "HALF DUPLEX");
                if (gmacdev->Speed == SPEED1000)
                {
                    LOG_I("Link is with 1000M Speed");
                    synopGMAC_set_mode(gmacdev, 0);
                }
                if (gmacdev->Speed == SPEED100)
                {
                    LOG_I("Link is with 100M Speed");
                    synopGMAC_set_mode(gmacdev, 1);
                }
                if (gmacdev->Speed == SPEED10)
                {
                    LOG_I("Link is with 10M Speed");
                    synopGMAC_set_mode(gmacdev, 2);
                }

                gmacdev->LinkState = data;
                eth_device_linkchange(&psNuGMAC->eth, RT_TRUE);
            }
        }

        //NU_GMAC_TRACE("%s: Interrupt enable: %08x, status:%08x\n", psNuGMAC->name, synopGMAC_get_ie(gmacdev), synopGMACReadReg(gmacdev->DmaBase, DmaStatus));
        //NU_GMAC_TRACE("%s: op:%08x\n", psNuGMAC->name, synopGMACReadReg(gmacdev->DmaBase, DmaControl));
        //NU_GMAC_TRACE("%s: debug:%08x\n", psNuGMAC->name, synopGMACReadReg(gmacdev->MacBase, GmacDebug));

        rt_thread_mdelay(1000);

    } //  while (1)

}

static void nu_memmgr_init(GMAC_MEMMGR_T *psMemMgr)
{
    psMemMgr->u32TxDescSize = TRANSMIT_DESC_SIZE;
    psMemMgr->u32RxDescSize = RECEIVE_DESC_SIZE;

    psMemMgr->psTXDescs = (DmaDesc *) rt_malloc_align(sizeof(DmaDesc) * psMemMgr->u32TxDescSize, cache_line_size());
    RT_ASSERT(psMemMgr->psTXDescs);
    LOG_D("[%s] First TXDescAddr= %p", __func__, psMemMgr->psTXDescs);
    flush_inv_cpu_cache(psMemMgr->psTXDescs, sizeof(DmaDesc) * psMemMgr->u32TxDescSize);

    psMemMgr->psRXDescs = (DmaDesc *) rt_malloc_align(sizeof(DmaDesc) * psMemMgr->u32RxDescSize, cache_line_size());
    RT_ASSERT(psMemMgr->psRXDescs);
    LOG_D("[%s] First RXDescAddr= %p", __func__, psMemMgr->psRXDescs);
    flush_inv_cpu_cache(psMemMgr->psRXDescs, sizeof(DmaDesc) * psMemMgr->u32RxDescSize);

    psMemMgr->psTXFrames = (PKT_FRAME_T *) rt_malloc_align(sizeof(PKT_FRAME_T) * psMemMgr->u32TxDescSize, cache_line_size());
    RT_ASSERT(psMemMgr->psTXFrames);
    LOG_D("[%s] First TXFrameAddr= %p", __func__, psMemMgr->psTXFrames);

    psMemMgr->psRXFrames = (PKT_FRAME_T *) rt_malloc_align(sizeof(PKT_FRAME_T) * psMemMgr->u32RxDescSize, cache_line_size());
    RT_ASSERT(psMemMgr->psRXFrames);
    LOG_D("[%s] First RXFrameAddr= %p", __func__, psMemMgr->psRXFrames);
}

static void nu_mii_init(synopGMACNetworkAdapter *adapter)
{
    /* MII setup */
    adapter->m_mii.phy_id_mask   = 0x1F;
    adapter->m_mii.reg_num_mask  = 0x1F;
    adapter->m_mii.adapter       = (void *)adapter;
    adapter->m_mii.mdio_read     = nu_gmac_mdio_read;
    adapter->m_mii.mdio_write    = nu_gmac_mdio_write;
    adapter->m_mii.phy_id        = adapter->m_gmacdev->PhyBase;
    adapter->m_mii.supports_gmii = mii_check_gmii_support(&adapter->m_mii);
}

static void nu_phy_link_monitor(nu_gmac_t psNuGMAC)
{
    rt_thread_t threadCtx = rt_thread_create(psNuGMAC->name,
                            nu_phy_monitor,
                            psNuGMAC,
                            4096,
                            25,
                            5);

    if (threadCtx != RT_NULL)
        rt_thread_startup(threadCtx);
}

static rt_err_t nu_gmac_init(rt_device_t device)
{
    s32 status = 0;
    char szTmp[32];
    int count;

    nu_gmac_t psNuGMAC = (nu_gmac_t)device;
    RT_ASSERT(psNuGMAC);

    synopGMACNetworkAdapter *adapter = psNuGMAC->adapter;
    synopGMACdevice *gmacdev = (synopGMACdevice *)adapter->m_gmacdev;
    GMAC_MEMMGR_T *psgmacmemmgr = (GMAC_MEMMGR_T *)adapter->m_gmacmemmgr;

    RT_ASSERT(gmacdev);
    RT_ASSERT(psgmacmemmgr);

    LOG_D("[%s] Init %s", __func__, psNuGMAC->name);

    synopGMAC_attach(gmacdev,
                     (u32)((rt_ubase_t)psNuGMAC->base + MACBASE),
                     (u32)((rt_ubase_t)psNuGMAC->base + DMABASE),
                     DEFAULT_PHY_BASE,
                     &psNuGMAC->mac_addr[0]);
    nu_mii_init(adapter);

    /* Reset to make RGMII/RMII setting take affect. */
    synopGMAC_reset(gmacdev);
    synopGMAC_read_version(gmacdev);
    LOG_I("%s: HW version is %08x", psNuGMAC->name, gmacdev->Version);

    /*Check for Phy initialization*/
    synopGMAC_set_mdc_clk_div(gmacdev, GmiiCsrClk2);
    gmacdev->ClockDivMdc = synopGMAC_get_mdc_clk_div(gmacdev);
    status = nu_gmac_check_phy_init(adapter);

    /*Set up the tx and rx descriptor queue/ring*/
    LOG_D("tx desc_queue");
    synopGMAC_setup_tx_desc_queue(gmacdev, &psgmacmemmgr->psTXDescs[0], TRANSMIT_DESC_SIZE, RINGMODE);
    synopGMAC_init_tx_desc_base(gmacdev);
    LOG_D("DmaTxBaseAddr = %08x", synopGMACReadReg(gmacdev->DmaBase, DmaTxBaseAddr));

    LOG_D("rx desc_queue");
    synopGMAC_setup_rx_desc_queue(gmacdev, &psgmacmemmgr->psRXDescs[0], RECEIVE_DESC_SIZE, RINGMODE);
    synopGMAC_init_rx_desc_base(gmacdev);
    LOG_D("DmaRxBaseAddr = %08x", synopGMACReadReg(gmacdev->DmaBase, DmaRxBaseAddr));

    /*Initialize the dma interface*/
    synopGMAC_dma_bus_mode_init(gmacdev, DmaBurstLength32 | DmaDescriptorSkip0/*DmaDescriptorSkip2*/ | DmaDescriptor8Words);
    synopGMAC_dma_control_init(gmacdev, DmaStoreAndForward | DmaTxSecondFrame | DmaRxThreshCtrl128);

    /*Initialize the mac interface*/
    gmacdev->Speed = SPEED1000;
    gmacdev->DuplexMode = FULLDUPLEX;
    synopGMAC_mac_init(gmacdev);

    synopGMAC_pause_control(gmacdev); // This enables the pause control in Full duplex mode of operation
    //synopGMAC_jumbo_frame_enable(gmacdev); // enable jumbo frame

#if defined(RT_LWIP_USING_HW_CHECKSUM)
    /*IPC Checksum offloading is enabled for this driver. Should only be used if Full Ip checksumm offload engine is configured in the hardware*/
    synopGMAC_enable_rx_chksum_offload(gmacdev);    //Enable the offload engine in the receive path
    synopGMAC_rx_tcpip_chksum_drop_enable(gmacdev); // This is default configuration, DMA drops the packets if error in encapsulated ethernet payload
#endif

    /* Set all RX frame buffers. */
    count = 0;
    do
    {
        u32 rx_dma_addr = (u32)VA2PA(&psgmacmemmgr->psRXFrames[count]);
        invalidate_cpu_cache(&psgmacmemmgr->psRXFrames[count], PKT_FRAME_BUF_SIZE);
        LOG_D("[%s] Set %d pkt frame buffer address - 0x%08x, size=%d", __func__, count, rx_dma_addr, PKT_FRAME_BUF_SIZE);
        status = synopGMAC_set_rx_qptr(gmacdev, rx_dma_addr, PKT_FRAME_BUF_SIZE, 0);
        if (status < 0)
        {
            LOG_E("status < 0!!");
            break;
        }
        count++;
    }
    while (count < RECEIVE_DESC_SIZE);

    synopGMAC_clear_interrupt(gmacdev);

    synopGMAC_disable_interrupt_all(gmacdev);
    synopGMAC_enable_interrupt(gmacdev, DmaIntEnable);
    LOG_D("%s: Interrupt enable: %08x", psNuGMAC->name, synopGMAC_get_ie(gmacdev));

    synopGMAC_enable_dma_rx(gmacdev);
    synopGMAC_enable_dma_tx(gmacdev);

    synopGMAC_set_mac_addr(gmacdev, GmacAddr0High, GmacAddr0Low, &psNuGMAC->mac_addr[0]);

    synopGMAC_set_mode(gmacdev, 0);
    nu_phy_link_monitor(psNuGMAC);

    /* Install ISR */
    LOG_D("[%s] Install %s ISR.", __func__, psNuGMAC->name);
    rt_snprintf(szTmp, sizeof(szTmp), "%s_rx", psNuGMAC->name);
    rt_hw_interrupt_install(psNuGMAC->irqn, nu_gmac_isr, (void *)psNuGMAC, szTmp);
    rt_hw_interrupt_umask(psNuGMAC->irqn);

    LOG_D("[%s] Init %s done", __func__, psNuGMAC->name);

    return RT_EOK;
}

static rt_err_t nu_gmac_open(rt_device_t dev, rt_uint16_t oflag)
{
    RT_UNUSED(dev);
    RT_UNUSED(oflag);
    return RT_EOK;
}

static rt_err_t nu_gmac_close(rt_device_t dev)
{
    RT_UNUSED(dev);
    return RT_EOK;
}

static rt_ssize_t nu_gmac_read(rt_device_t dev, rt_off_t pos, void *buffer, rt_size_t size)
{
    RT_UNUSED(dev);
    RT_UNUSED(pos);
    RT_UNUSED(buffer);
    RT_UNUSED(size);
    rt_set_errno(-RT_ENOSYS);
    return 0;
}

static rt_ssize_t nu_gmac_write(rt_device_t dev, rt_off_t pos, const void *buffer, rt_size_t size)
{
    RT_UNUSED(dev);
    RT_UNUSED(pos);
    RT_UNUSED(buffer);
    RT_UNUSED(size);
    rt_set_errno(-RT_ENOSYS);
    return 0;
}

static rt_err_t nu_gmac_control(rt_device_t device, int cmd, void *args)
{
    rt_err_t ret = RT_EOK;
    nu_gmac_t psNuGMAC = (nu_gmac_t)device;
    RT_ASSERT(device);

    switch (cmd)
    {
    case NIOCTL_GADDR:
        if (args)
        {
            rt_memcpy(args, &psNuGMAC->mac_addr[0], 6);
        }
        else
        {
            ret = -RT_ERROR;
        }
        break;

    default:
        break;
    }

    return ret;
}

rt_err_t nu_gmac_tx(rt_device_t device, struct pbuf *p)
{
    rt_err_t ret = -RT_ERROR;
    nu_gmac_t psNuGMAC = (nu_gmac_t)device;
    synopGMACNetworkAdapter *adapter;
    synopGMACdevice *gmacdev;
    GMAC_MEMMGR_T *psgmacmemmgr;
    u32 index;
    u8 *pu8PktData;
    struct pbuf *q;
    rt_uint32_t offset = 0;
    u32 offload_needed;
    s32 status;

    RT_ASSERT(psNuGMAC != RT_NULL);
    RT_ASSERT(p != RT_NULL);

    if (p->tot_len > PKT_FRAME_BUF_SIZE)
    {
        LOG_E("%s: TX frame too large (%u > %u)", psNuGMAC->name, p->tot_len, PKT_FRAME_BUF_SIZE);
        return -RT_ENOMEM;
    }

    adapter = (synopGMACNetworkAdapter *)psNuGMAC->adapter;
    gmacdev = (synopGMACdevice *)adapter->m_gmacdev;
    psgmacmemmgr = (GMAC_MEMMGR_T *)adapter->m_gmacmemmgr;

    synop_handle_transmit_over(gmacdev);

    if (synopGMAC_is_desc_owned_by_dma(gmacdev->TxNextDesc))
    {
        LOG_W("%s: TX descriptor ring is full", psNuGMAC->name);
        return -RT_EBUSY;
    }

    index = gmacdev->TxNext;
    pu8PktData = (u8 *)&psgmacmemmgr->psTXFrames[index];

    LOG_D("%s: Transmitting data(%p-%d) start.", psNuGMAC->name, pu8PktData, p->tot_len);

    /* Copy to TX data buffer. */
    for (q = p; q != RT_NULL; q = q->next)
    {
        rt_memcpy(&pu8PktData[offset], q->payload, q->len);
        offset += q->len;
    }

    flush_cpu_cache(pu8PktData, offset);

#if defined(RT_LWIP_USING_HW_CHECKSUM)
    offload_needed = 1;
#else
    offload_needed = 0;
#endif

    status = synopGMAC_xmit_frames(gmacdev, pu8PktData, offset, offload_needed, 0);
    if (status != 0)
    {
        LOG_E("%s No More Free Tx skb", __func__);
        ret = -RT_ERROR;
        goto exit_nu_gmac_tx;
    }

    LOG_D("%s: Transmitting data(%p-%d) done.", psNuGMAC->name, pu8PktData, p->tot_len);

    ret = RT_EOK;

exit_nu_gmac_tx:

    return ret;
}

static void nu_gmac_assign_macaddr(nu_gmac_t psNuGMAC)
{
    if ((psNuGMAC->base == GMAC0) && (SYS->MACAD0LSR != 0))
    {
        psNuGMAC->mac_addr[0] = (SYS->MACAD0LSR >> 0)  & 0xFF;
        psNuGMAC->mac_addr[1] = (SYS->MACAD0LSR >> 8)  & 0xFF;
        psNuGMAC->mac_addr[2] = (SYS->MACAD0LSR >> 16) & 0xFF;
        psNuGMAC->mac_addr[3] = (SYS->MACAD0LSR >> 24) & 0xFF;
        psNuGMAC->mac_addr[4] = (SYS->MACAD0HSR >> 0)  & 0xFF;
        psNuGMAC->mac_addr[5] = (SYS->MACAD0HSR >> 8)  & 0xFF;
    }
    else if ((psNuGMAC->base == GMAC1) && (SYS->MACAD1LSR != 0))
    {
        psNuGMAC->mac_addr[0] = (SYS->MACAD1LSR >> 0)  & 0xFF;
        psNuGMAC->mac_addr[1] = (SYS->MACAD1LSR >> 8)  & 0xFF;
        psNuGMAC->mac_addr[2] = (SYS->MACAD1LSR >> 16) & 0xFF;
        psNuGMAC->mac_addr[3] = (SYS->MACAD1LSR >> 24) & 0xFF;
        psNuGMAC->mac_addr[4] = (SYS->MACAD1HSR >> 0)  & 0xFF;
        psNuGMAC->mac_addr[5] = (SYS->MACAD1HSR >> 8)  & 0xFF;
    }
    else
    {
        static uint32_t seed_value = 0x94539452;

        /* Assign MAC address */
        psNuGMAC->mac_addr[0] = 0x82;
        psNuGMAC->mac_addr[1] = 0x06;
        psNuGMAC->mac_addr[2] = 0x21;
        psNuGMAC->mac_addr[3] = (seed_value >> 16) & 0xff;
        psNuGMAC->mac_addr[4] = (seed_value >> 8) & 0xff;
        psNuGMAC->mac_addr[5] = (seed_value) & 0xff;

        seed_value++;
    }

    LOG_I("[%s] MAC address: %02X:%02X:%02X:%02X:%02X:%02X", \
          psNuGMAC->name,
          psNuGMAC->mac_addr[0], \
          psNuGMAC->mac_addr[1], \
          psNuGMAC->mac_addr[2], \
          psNuGMAC->mac_addr[3], \
          psNuGMAC->mac_addr[4], \
          psNuGMAC->mac_addr[5]);
}

int32_t nu_gmac_adapter_init(nu_gmac_t psNuGMAC)
{
    synopGMACNetworkAdapter *adapter;

    RT_ASSERT(psNuGMAC);

    /* Allocate net adapter */
    adapter = (synopGMACNetworkAdapter *)rt_malloc_align(sizeof(synopGMACNetworkAdapter), cache_line_size());
    RT_ASSERT(adapter);
    rt_memset((void *)adapter, 0, sizeof(synopGMACNetworkAdapter));

    /* Allocate device */
    adapter->m_gmacdev = (synopGMACdevice *) rt_malloc_align(sizeof(synopGMACdevice), cache_line_size());
    RT_ASSERT(adapter->m_gmacdev);
    rt_memset((char *)adapter->m_gmacdev, 0, sizeof(synopGMACdevice));

    /* Allocate memory management */
    adapter->m_gmacmemmgr = (GMAC_MEMMGR_T *) rt_malloc_align(sizeof(GMAC_MEMMGR_T), cache_line_size());
    RT_ASSERT(adapter->m_gmacmemmgr);
    nu_memmgr_init(adapter->m_gmacmemmgr);

    /* Store adapter to priv */
    psNuGMAC->adapter = adapter;

    return 0;
}

int rt_hw_gmac_init(void)
{
    int i;
    rt_err_t ret = RT_EOK;

    for (i = (GMAC_START + 1); i < GMAC_CNT; i++)
    {
        nu_gmac_t psNuGMAC = (nu_gmac_t)&nu_gmac_arr[i];

        /* Register member functions */
        psNuGMAC->eth.parent.type       = RT_Device_Class_NetIf;
#if defined(RT_USING_DEVICE_OPS)
        psNuGMAC->eth.parent.ops        = &gmac_ops;
#else
        psNuGMAC->eth.parent.init       = nu_gmac_init;
        psNuGMAC->eth.parent.open       = nu_gmac_open;
        psNuGMAC->eth.parent.close      = nu_gmac_close;
        psNuGMAC->eth.parent.read       = nu_gmac_read;
        psNuGMAC->eth.parent.write      = nu_gmac_write;
        psNuGMAC->eth.parent.control    = nu_gmac_control;
#endif
        psNuGMAC->eth.parent.user_data  = psNuGMAC;
        psNuGMAC->eth.eth_rx            = nu_gmac_rx;
        psNuGMAC->eth.eth_tx            = nu_gmac_tx;

        /* Set MAC address */
        nu_gmac_assign_macaddr(psNuGMAC);

        /* Initial GMAC adapter */
        nu_gmac_adapter_init(psNuGMAC);

        /* Register eth device */
        ret = eth_device_init(&psNuGMAC->eth, psNuGMAC->name);
        RT_ASSERT(ret == RT_EOK);
    }

    return 0;
}
INIT_DEVICE_EXPORT(rt_hw_gmac_init);

/* Other Implementations (e.g., MSH commands) --------------------------------*/
#if 0
/*
    Remeber src += lwipiperf_SRCS in components\net\lwip\lwip-*\SConscript
*/
#include "lwip/apps/lwiperf.h"

static void
lwiperf_report(void *arg, enum lwiperf_report_type report_type,
               const ip_addr_t *local_addr, u16_t local_port, const ip_addr_t *remote_addr, u16_t remote_port,
               u32_t bytes_transferred, u32_t ms_duration, u32_t bandwidth_kbitpsec)
{
    LWIP_UNUSED_ARG(arg);
    LWIP_UNUSED_ARG(local_addr);
    LWIP_UNUSED_ARG(local_port);

    rt_kprintf("IPERF report: type=%d, remote: %s:%d, total bytes: %"U32_F", duration in ms: %"U32_F", kbits/s: %"U32_F"\n",
               (int)report_type, ipaddr_ntoa(remote_addr), (int)remote_port, bytes_transferred, ms_duration, bandwidth_kbitpsec);
}

int lwiperf_example_init(void)
{
    lwiperf_start_tcp_server_default(lwiperf_report, NULL);

    return 0;
}
MSH_CMD_EXPORT_ALIAS(lwiperf_example_init, nu_lwiperf_example_init, start lwip tcp server);
INIT_APP_EXPORT(lwiperf_example_init);
#endif

#endif /* if defined(BSP_USING_GMAC) */
