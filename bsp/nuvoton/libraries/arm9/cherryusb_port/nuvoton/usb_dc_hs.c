/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdint.h>
#include <string.h>
#include "NuMicro.h"
#include "drv_sys.h"
#include "usbd_core.h"
#include "glue_nuvoton.h"

#ifndef USBD_MAX_ENDPOINT_NUM
#define USBD_MAX_ENDPOINT_NUM (USBD_MAX_EP)
#endif

#ifndef USBD_EP0_MAX_PACKET_SIZE
#define USBD_EP0_MAX_PACKET_SIZE (64U)
#endif

/* Nuvoton ARM9 USBD embedded endpoint SRAM is 4 KB */
#ifndef USBD_BUF_SIZE
#define USBD_BUF_SIZE (4096U)
#endif

#if defined(SOC_SERIES_NUC980)
#define NU_USBD_IRQ IRQ_UDC
#else
#define NU_USBD_IRQ IRQ_USBD
#endif

#define USBD_HW(port) ((USBD_T *)g_usbdev_bus[port].reg_base)

typedef enum
{
    PERIPH_EPA = 0,
    PERIPH_EPB = 1,
    PERIPH_EPC = 2,
    PERIPH_EPD = 3,
    PERIPH_EPE = 4,
    PERIPH_EPF = 5,
    PERIPH_EPG = 6,
    PERIPH_EPH = 7,
    PERIPH_EPI = 8,
    PERIPH_EPJ = 9,
    PERIPH_EPK = 10,
    PERIPH_EPL = 11,
    PERIPH_MAX_EP = USBD_MAX_ENDPOINT_NUM,
} EP_Num_t;

static const uint8_t epcfg_eptype_table[] = {
    [USB_ENDPOINT_TYPE_ISOCHRONOUS] = 3U << USBD_EPCFG_EPTYPE_Pos,
    [USB_ENDPOINT_TYPE_BULK] = 1U << USBD_EPCFG_EPTYPE_Pos,
    [USB_ENDPOINT_TYPE_INTERRUPT] = 2U << USBD_EPCFG_EPTYPE_Pos,
};

static const uint8_t eprspctl_eptype_table[] = {
    [USB_ENDPOINT_TYPE_ISOCHRONOUS] = 2U << USBD_EPRSPCTL_MODE_Pos, /* Fly Mode */
    [USB_ENDPOINT_TYPE_BULK] = 0U << USBD_EPRSPCTL_MODE_Pos,        /* Auto-Validate Mode */
    [USB_ENDPOINT_TYPE_INTERRUPT] = 1U << USBD_EPRSPCTL_MODE_Pos,   /* Manual-Validate Mode */
};

typedef struct
{
    uint16_t ep_mps;
    uint8_t * volatile xfer_buf;
    volatile uint32_t xfer_len;
    volatile uint32_t actual_xfer_len;
    uint8_t ep_addr;
} usb_dc_ep_state;

typedef struct
{
    uint8_t dev_addr;
    volatile uint8_t usbd_set_address_flag;
    uint32_t bufseg_addr;
    volatile uint8_t setup_packet[8];
    usb_dc_ep_state ep_state[PERIPH_MAX_EP];
    usb_dc_ep_state cep_state[2];
} usb_dc_config_priv;

static usb_dc_config_priv g_nuvoton_udc[1];

static void nu_usbd_isr(int vector, void *param);

static void nu_usbd_wait_phy_clock(USBD_T *husbd)
{
    uint32_t timeout = 0x10000UL;
    uint32_t saved_mps = husbd->EP[EPA].EPMPS;

    while (timeout-- > 0U)
    {
        husbd->EP[EPA].EPMPS = 0x20UL;
        if (husbd->EP[EPA].EPMPS == 0x20UL)
        {
            break;
        }
    }

    if (saved_mps != 0U)
    {
        husbd->EP[EPA].EPMPS = saved_mps;
    }
}

static USBD_EP_T *USBD_EndpointEntry(uint8_t busid, uint8_t ep_addr, bool add)
{
    EP_Num_t ep_index;
    USBD_T *husbd = USBD_HW(busid);
    USBD_EP_T *periph_ep;
    usb_dc_ep_state *ep_state;

    for (ep_index = PERIPH_EPA, ep_state = &g_nuvoton_udc->ep_state[PERIPH_EPA], periph_ep = husbd->EP;
         ep_index < PERIPH_MAX_EP;
         ep_index++, ep_state++, periph_ep++)
    {
        if (add)
        {
            if (0U == (periph_ep->EPCFG & USBD_EPCFG_EPEN_Msk))
            {
                return periph_ep;
            }
        }
        else if (ep_state->ep_addr == ep_addr)
        {
            return periph_ep;
        }
    }

    return NULL;
}

static void USBD_EndpointConfigureBuffer(uint8_t busid)
{
    EP_Num_t ep_index;
    USBD_EP_T *periph_ep;

    g_nuvoton_udc->bufseg_addr = USBD_EP0_MAX_PACKET_SIZE;

    for (ep_index = PERIPH_EPA, periph_ep = &USBD_HW(busid)->EP[PERIPH_EPA];
         ep_index < PERIPH_MAX_EP;
         ep_index++, periph_ep++)
    {
        if ((0U == (periph_ep->EPCFG & USBD_EPCFG_EPEN_Msk)) || (g_nuvoton_udc->ep_state[ep_index].ep_mps == 0U))
        {
            continue;
        }

        periph_ep->EPBUFSTART = g_nuvoton_udc->bufseg_addr;
        periph_ep->EPBUFEND = g_nuvoton_udc->bufseg_addr + g_nuvoton_udc->ep_state[ep_index].ep_mps - 1U;
        g_nuvoton_udc->bufseg_addr += g_nuvoton_udc->ep_state[ep_index].ep_mps;
        periph_ep->EPMPS = g_nuvoton_udc->ep_state[ep_index].ep_mps;
    }
}

/* ARM926EJ-S safe FIFO write (uses 32-bit writes only when source pointer is 4-byte aligned) */
static void USBD_WriteEpBuffer(volatile uint32_t *u32EpDat, const uint8_t *u8Src, uint32_t num)
{
    uint32_t i = 0U;

    if (((uintptr_t)u8Src & 0x3U) == 0U)
    {
        for (; i + 4U <= num; i += 4U, u8Src += 4U)
        {
            outpw(u32EpDat, *((const uint32_t *)u8Src));
        }
    }

    for (; i < num; i++)
    {
        outpb(u32EpDat, *u8Src++);
    }
}

/* ARM926EJ-S safe FIFO read (uses 32-bit reads only when destination pointer is 4-byte aligned) */
static void USBD_ReadEpBuffer(uint8_t *u8Dst, volatile uint32_t *u32EpDat, uint32_t num)
{
    uint32_t i = 0U;

    if (((uintptr_t)u8Dst & 0x3U) == 0U)
    {
        for (; i + 4U <= num; i += 4U, u8Dst += 4U)
        {
            *((uint32_t *)u8Dst) = inpw(u32EpDat);
        }
    }

    for (; i < num; i++)
    {
        *u8Dst++ = inpb(u32EpDat);
    }
}

int usb_hs_dc_init(uint8_t busid)
{
    USBD_T *husbd = USBD_HW(busid);

    /* Enable UTMI PHY while keeping DPPUEN low (SE0) so host detects re-enumeration after USB Boot */
    husbd->PHYCTL = (husbd->PHYCTL | USBD_PHYCTL_PHYEN_Msk) & (~USBD_PHYCTL_DPPUEN_Msk);
    nu_usbd_wait_phy_clock(husbd);
    rt_thread_mdelay(50);

    /* Enable USB BUS & CEP interrupts */
    husbd->GINTEN = (USBD_GINTEN_USBIE_Msk | USBD_GINTEN_CEPIE_Msk);
    husbd->BUSINTEN = (USBD_BUSINTEN_DMADONEIEN_Msk | USBD_BUSINTEN_RESUMEIEN_Msk |
                       USBD_BUSINTEN_RSTIEN_Msk | USBD_BUSINTEN_VBUSDETIEN_Msk);

    rt_hw_interrupt_install(NU_USBD_IRQ, nu_usbd_isr, (void *)(uintptr_t)busid, "usbd");
    rt_hw_interrupt_set_priority(NU_USBD_IRQ, IRQ_LEVEL_1);
    rt_hw_interrupt_umask(NU_USBD_IRQ);

    /* Enable High-Speed negotiation and D+ pull-up */
    husbd->OPER = USBD_OPER_HISPDEN_Msk;
    husbd->PHYCTL |= USBD_PHYCTL_DPPUEN_Msk;

    return 0;
}

int usb_hs_dc_deinit(uint8_t busid)
{
    USBD_T *husbd = USBD_HW(busid);
    EP_Num_t ep_index;

    for (ep_index = PERIPH_EPA; ep_index < PERIPH_MAX_EP; ep_index++)
    {
        husbd->EP[ep_index].EPCFG = 0U;
    }

    rt_hw_interrupt_mask(NU_USBD_IRQ);
    memset((void *)g_nuvoton_udc, 0, sizeof(g_nuvoton_udc));
    husbd->PHYCTL &= ~USBD_PHYCTL_DPPUEN_Msk;

    return 0;
}

int usbd_hs_set_address(uint8_t busid, const uint8_t addr)
{
    USBD_T *husbd = USBD_HW(busid);
    uint8_t usbd_addr = (uint8_t)husbd->FADDR;

    if ((usbd_addr == 0U) && (usbd_addr != addr))
    {
        g_nuvoton_udc->dev_addr = addr;
        g_nuvoton_udc->usbd_set_address_flag = 1U;
    }

    return 0;
}

int usbd_hs_set_remote_wakeup(uint8_t busid)
{
    (void)busid;
    return -1;
}

uint8_t usbd_hs_get_port_speed(uint8_t busid)
{
    USBD_T *husbd = USBD_HW(busid);
    return (husbd->OPER & USBD_OPER_CURSPD_Msk) ? USB_SPEED_HIGH : USB_SPEED_FULL;
}

int usbd_hs_ep_close(uint8_t busid, const uint8_t ep)
{
    USBD_T *husbd = USBD_HW(busid);
    USBD_EP_T *periph_ep = USBD_EndpointEntry(busid, ep, false);
    usb_dc_ep_state *ep_state;

    if (USB_EP_GET_IDX(ep) != 0U)
    {
        if (periph_ep != NULL)
        {
            uint8_t periph_epnum = (uint8_t)(periph_ep - husbd->EP);
            ep_state = &g_nuvoton_udc->ep_state[periph_epnum];
            memset((void *)ep_state, 0, sizeof(usb_dc_ep_state));
            husbd->GINTEN &= ~(USBD_GINTEN_EPAIE_Msk << periph_epnum);
            periph_ep->EPCFG = 0U;
            periph_ep->EPRSPCTL = USB_EP_RSPCTL_TOGGLE;
        }
    }
    else
    {
        ep_state = &g_nuvoton_udc->cep_state[USB_EP_DIR_IS_IN(ep)];
        memset((void *)ep_state, 0, sizeof(usb_dc_ep_state));
    }

    USBD_EndpointConfigureBuffer(busid);

    return 0;
}

int usbd_hs_ep_open(uint8_t busid, const struct usb_endpoint_descriptor *ep)
{
    uint32_t ep_dir_mask, ep_type_mask;
    uint16_t ep_mps;
    uint8_t ep_num;
    uint8_t ep_dir;
    USBD_T *husbd;
    usb_dc_ep_state *ep_state;

    if ((ep == NULL) || (busid >= CONFIG_USBDEV_MAX_BUS))
    {
        return -1;
    }

    ep_mps = USB_GET_MAXPACKETSIZE(ep->wMaxPacketSize);
    if (ep_mps == 0U)
    {
        return -1;
    }

    ep_num = USB_EP_GET_IDX(ep->bEndpointAddress);
    ep_dir = USB_EP_DIR_IS_IN(ep->bEndpointAddress);
    husbd = USBD_HW(busid);

    usbd_hs_ep_close(busid, ep->bEndpointAddress);

    if (ep_num != 0U)
    {
        USBD_EP_T *periph_ep = USBD_EndpointEntry(busid, ep->bEndpointAddress, true);
        uint8_t periph_epnum;

        if (periph_ep == NULL)
        {
            return -1;
        }

        periph_epnum = (uint8_t)(periph_ep - husbd->EP);
        ep_state = &g_nuvoton_udc->ep_state[periph_epnum];

        if ((g_nuvoton_udc->bufseg_addr + ep_mps) > USBD_BUF_SIZE)
        {
            USB_LOG_ERR("USB buffer is insufficient\n");
            return -2;
        }

        periph_ep->EPRSPCTL = (USB_EP_RSPCTL_FLUSH | eprspctl_eptype_table[USB_GET_ENDPOINT_TYPE(ep->bmAttributes)]);

        ep_dir_mask = ep_dir ? USB_EP_CFG_DIR_IN : USB_EP_CFG_DIR_OUT;
        ep_type_mask = epcfg_eptype_table[USB_GET_ENDPOINT_TYPE(ep->bmAttributes)];

        periph_ep->EPCFG = (((uint32_t)ep_num << USBD_EPCFG_EPNUM_Pos) | ep_dir_mask | ep_type_mask | USBD_EPCFG_EPEN_Msk);
        husbd->GINTEN |= (USBD_GINTEN_EPAIE_Msk << periph_epnum);
    }
    else
    {
        ep_state = &g_nuvoton_udc->cep_state[ep_dir];
    }

    ep_state->ep_addr = ep->bEndpointAddress;
    ep_state->ep_mps = ep_mps;

    USBD_EndpointConfigureBuffer(busid);

    return 0;
}

int usbd_hs_ep_set_stall(uint8_t busid, const uint8_t ep)
{
    if (USB_EP_GET_IDX(ep) != 0U)
    {
        USBD_EP_T *periph_ep = USBD_EndpointEntry(busid, ep, false);
        if (periph_ep != NULL)
        {
            periph_ep->EPRSPCTL = (periph_ep->EPRSPCTL & 0xF7UL) | USBD_EPRSPCTL_HALT_Msk;
        }
    }
    else
    {
        USBD_HW(busid)->CEPCTL = USBD_CEPCTL_STALLEN_Msk;
    }

    return 0;
}

int usbd_hs_ep_clear_stall(uint8_t busid, const uint8_t ep)
{
    if (USB_EP_GET_IDX(ep) != 0U)
    {
        USBD_EP_T *periph_ep = USBD_EndpointEntry(busid, ep, false);
        if (periph_ep != NULL)
        {
            periph_ep->EPRSPCTL = (periph_ep->EPRSPCTL & USBD_EPRSPCTL_MODE_Msk) | USBD_EPRSPCTL_TOGGLE_Msk;
        }
    }

    return 0;
}

int usbd_hs_ep_is_stalled(uint8_t busid, const uint8_t ep, uint8_t *stalled)
{
    if ((stalled == NULL) || (busid >= CONFIG_USBDEV_MAX_BUS))
    {
        return -1;
    }

    if (USB_EP_GET_IDX(ep) != 0U)
    {
        USBD_EP_T *periph_ep = USBD_EndpointEntry(busid, ep, false);
        *stalled = ((periph_ep != NULL) && ((periph_ep->EPRSPCTL & USBD_EPRSPCTL_HALT_Msk) != 0U)) ? 1U : 0U;
    }
    else
    {
        *stalled = 0U;
    }

    return 0;
}

int usbd_hs_ep_start_write(uint8_t busid, const uint8_t ep, const uint8_t *data, uint32_t data_len)
{
    usb_dc_ep_state *ep_state;
    USBD_T *husbd = USBD_HW(busid);
    USBD_EP_T *periph_ep = NULL;

    if ((data == NULL) && (data_len != 0U))
    {
        return -1;
    }

    if (USB_EP_GET_IDX(ep) != 0U)
    {
        periph_ep = USBD_EndpointEntry(busid, ep, false);
        if (periph_ep == NULL)
        {
            return -2;
        }
        ep_state = &g_nuvoton_udc->ep_state[periph_ep - husbd->EP];
    }
    else
    {
        ep_state = &g_nuvoton_udc->cep_state[USB_EP_DIR_IS_IN(ep)];
    }

    ep_state->xfer_buf = (uint8_t *)data;
    ep_state->xfer_len = data_len;
    ep_state->actual_xfer_len = 0U;

    if (USB_EP_GET_IDX(ep) != 0U)
    {
        periph_ep->EPRSPCTL = (periph_ep->EPRSPCTL & USBD_EPRSPCTL_MODE_Msk) | USBD_EPRSPCTL_FLUSH_Msk;
        periph_ep->EPINTEN = USBD_EPINTEN_BUFEMPTYIEN_Msk;
    }
    else if (ep_state->xfer_len != 0U)
    {
        husbd->CEPCTL = USBD_CEPCTL_FLUSH_Msk;
        husbd->CEPINTSTS = USBD_CEPINTSTS_INTKIF_Msk;
        husbd->CEPINTEN = USBD_CEPINTEN_INTKIEN_Msk;
    }
    else
    {
        /* Zero-Length status stage */
        husbd->CEPINTSTS = USBD_CEPINTSTS_STSDONEIF_Msk;
        husbd->CEPCTL = USB_CEPCTL_NAKCLR;
        husbd->CEPINTEN = USBD_CEPINTEN_STSDONEIEN_Msk;
    }

    return 0;
}

int usbd_hs_ep_start_read(uint8_t busid, const uint8_t ep, uint8_t *data, uint32_t data_len)
{
    usb_dc_ep_state *ep_state;
    USBD_T *husbd = USBD_HW(busid);
    USBD_EP_T *periph_ep;

    if ((data == NULL) && (data_len != 0U))
    {
        return -1;
    }

    if (USB_EP_GET_IDX(ep) != 0U)
    {
        periph_ep = USBD_EndpointEntry(busid, ep, false);
        if (periph_ep == NULL)
        {
            return -2;
        }
        ep_state = &g_nuvoton_udc->ep_state[periph_ep - husbd->EP];
    }
    else
    {
        ep_state = &g_nuvoton_udc->cep_state[USB_EP_DIR_IS_IN(ep)];
    }

    ep_state->xfer_buf = data;
    ep_state->xfer_len = data_len;
    ep_state->actual_xfer_len = 0U;

    if (USB_EP_GET_IDX(ep) != 0U)
    {
        periph_ep->EPINTEN = USBD_EPINTEN_RXPKIEN_Msk;
    }
    else
    {
        if (ep_state->xfer_len != 0U)
        {
            /* Receive Control OUT data packets asynchronously via RXPKIF */
            husbd->CEPINTSTS = USBD_CEPINTSTS_RXPKIF_Msk;
            husbd->CEPINTEN = (USBD_CEPINTEN_RXPKIEN_Msk | USBD_CEPINTEN_SETUPPKIEN_Msk);
        }
        else
        {
            usbd_event_ep_out_complete_handler(busid, 0x00U, 0U);
        }
    }

    return 0;
}

static void USBD_BusReset(uint8_t busid)
{
    USBD_T *husbd = USBD_HW(busid);
    EP_Num_t ep_index;

    memset((void *)g_nuvoton_udc->ep_state, 0, PERIPH_MAX_EP * sizeof(usb_dc_ep_state));
    memset((void *)g_nuvoton_udc->cep_state, 0, 2U * sizeof(usb_dc_ep_state));

    for (ep_index = PERIPH_EPA; ep_index < PERIPH_MAX_EP; ep_index++)
    {
        husbd->EP[ep_index].EPCFG = 0U;
    }

    husbd->FADDR = 0U;
    g_nuvoton_udc->dev_addr = 0U;
    g_nuvoton_udc->usbd_set_address_flag = 0U;

    husbd->CEPBUFSTART = 0U;
    husbd->CEPBUFEND = USBD_EP0_MAX_PACKET_SIZE - 1U;
    g_nuvoton_udc->bufseg_addr = USBD_EP0_MAX_PACKET_SIZE;
}

static void nu_usbd_bus_isr(uint8_t busid, USBD_T *husbd)
{
    uint32_t bus_sts = husbd->BUSINTSTS & husbd->BUSINTEN;

    if (bus_sts & USBD_BUSINTSTS_SOFIF_Msk)
    {
        husbd->BUSINTSTS = USBD_BUSINTSTS_SOFIF_Msk;
    }

    if (bus_sts & USBD_BUSINTSTS_RSTIF_Msk)
    {
        USBD_BusReset(busid);

        husbd->CEPINTEN = (USBD_CEPINTEN_SETUPPKIEN_Msk | USBD_CEPINTEN_STSDONEIEN_Msk);
        husbd->BUSINTEN = (USBD_BUSINTEN_RSTIEN_Msk | USBD_BUSINTEN_RESUMEIEN_Msk |
                           USBD_BUSINTEN_SUSPENDIEN_Msk | USBD_BUSINTEN_VBUSDETIEN_Msk);
        husbd->BUSINTSTS = USBD_BUSINTSTS_RSTIF_Msk;
        husbd->CEPINTSTS = 0x1FFCUL;
        usbd_event_reset_handler(busid);
    }

    if (bus_sts & USBD_BUSINTSTS_RESUMEIF_Msk)
    {
        husbd->PHYCTL |= (USBD_PHYCTL_PHYEN_Msk | USBD_PHYCTL_DPPUEN_Msk);
        nu_usbd_wait_phy_clock(husbd);

        husbd->BUSINTEN = (USBD_BUSINTEN_RSTIEN_Msk | USBD_BUSINTEN_SUSPENDIEN_Msk | USBD_BUSINTEN_VBUSDETIEN_Msk);
        husbd->BUSINTSTS = USBD_BUSINTSTS_RESUMEIF_Msk;
        usbd_event_resume_handler(busid);
    }

    if (bus_sts & USBD_BUSINTSTS_SUSPENDIF_Msk)
    {
        husbd->BUSINTEN = (USBD_BUSINTEN_RSTIEN_Msk | USBD_BUSINTEN_RESUMEIEN_Msk |
                           USBD_BUSINTEN_SUSPENDIEN_Msk | USBD_BUSINTEN_VBUSDETIEN_Msk);
        husbd->BUSINTSTS = USBD_BUSINTSTS_SUSPENDIF_Msk;
        usbd_event_suspend_handler(busid);
    }

    if (bus_sts & USBD_BUSINTSTS_HISPDIF_Msk)
    {
        husbd->CEPINTEN = USBD_CEPINTEN_SETUPPKIEN_Msk;
        husbd->BUSINTSTS = USBD_BUSINTSTS_HISPDIF_Msk;
    }

    if (bus_sts & USBD_BUSINTSTS_DMADONEIF_Msk)
    {
        husbd->BUSINTSTS = USBD_BUSINTSTS_DMADONEIF_Msk;
    }

    if (bus_sts & USBD_BUSINTSTS_PHYCLKVLDIF_Msk)
    {
        husbd->BUSINTSTS = USBD_BUSINTSTS_PHYCLKVLDIF_Msk;
    }

    if (bus_sts & USBD_BUSINTSTS_VBUSDETIF_Msk)
    {
        if (husbd->PHYCTL & USBD_PHYCTL_VBUSDET_Msk)
        {
            husbd->PHYCTL |= (USBD_PHYCTL_PHYEN_Msk | USBD_PHYCTL_DPPUEN_Msk);
            nu_usbd_wait_phy_clock(husbd);
            husbd->OPER = USBD_OPER_HISPDEN_Msk;
            usbd_event_connect_handler(busid);
        }
        else
        {
            husbd->PHYCTL &= ~USBD_PHYCTL_DPPUEN_Msk;
            usbd_event_disconnect_handler(busid);
        }

        husbd->BUSINTSTS = USBD_BUSINTSTS_VBUSDETIF_Msk;
    }
}

static void nu_usbd_cep_isr(uint8_t busid, USBD_T *husbd)
{
    uint32_t cep_sts = husbd->CEPINTSTS & husbd->CEPINTEN;
    usb_dc_ep_state *ep_state;

    if (cep_sts & USBD_CEPINTSTS_SETUPTKIF_Msk)
    {
        husbd->CEPINTSTS = USBD_CEPINTSTS_SETUPTKIF_Msk;
        return;
    }

    if (cep_sts & USBD_CEPINTSTS_SETUPPKIF_Msk)
    {
        husbd->CEPINTSTS = USBD_CEPINTSTS_SETUPPKIF_Msk;

        g_nuvoton_udc->setup_packet[0] = (uint8_t)((husbd->SETUP1_0 >> 0) & 0xFFU);
        g_nuvoton_udc->setup_packet[1] = (uint8_t)((husbd->SETUP1_0 >> 8) & 0xFFU);
        g_nuvoton_udc->setup_packet[2] = (uint8_t)((husbd->SETUP3_2 >> 0) & 0xFFU);
        g_nuvoton_udc->setup_packet[3] = (uint8_t)((husbd->SETUP3_2 >> 8) & 0xFFU);
        g_nuvoton_udc->setup_packet[4] = (uint8_t)((husbd->SETUP5_4 >> 0) & 0xFFU);
        g_nuvoton_udc->setup_packet[5] = (uint8_t)((husbd->SETUP5_4 >> 8) & 0xFFU);
        g_nuvoton_udc->setup_packet[6] = (uint8_t)((husbd->SETUP7_6 >> 0) & 0xFFU);
        g_nuvoton_udc->setup_packet[7] = (uint8_t)((husbd->SETUP7_6 >> 8) & 0xFFU);
        usbd_event_ep0_setup_complete_handler(busid, (uint8_t *)g_nuvoton_udc->setup_packet);
        return;
    }

    if (cep_sts & USBD_CEPINTSTS_OUTTKIF_Msk)
    {
        husbd->CEPINTSTS = USBD_CEPINTSTS_OUTTKIF_Msk;
        husbd->CEPINTEN = USBD_CEPINTEN_STSDONEIEN_Msk;
        return;
    }

    if (cep_sts & USBD_CEPINTSTS_INTKIF_Msk)
    {
        husbd->CEPINTSTS = USBD_CEPINTSTS_INTKIF_Msk;

        if (!(cep_sts & USBD_CEPINTSTS_STSDONEIF_Msk))
        {
            uint8_t *data_to_transfer;
            uint32_t num_to_transfer;

            husbd->CEPINTSTS = USBD_CEPINTSTS_TXPKIF_Msk;
            ep_state = &g_nuvoton_udc->cep_state[1];

            data_to_transfer = ep_state->xfer_buf + ep_state->actual_xfer_len;
            num_to_transfer = MIN(ep_state->xfer_len - ep_state->actual_xfer_len, ep_state->ep_mps);

            USBD_WriteEpBuffer(&husbd->cep.CEPDAT, data_to_transfer, num_to_transfer);
            ep_state->actual_xfer_len += num_to_transfer;

            husbd->CEPINTEN = USBD_CEPINTEN_TXPKIEN_Msk;
            husbd->CEPTXCNT = num_to_transfer;
        }
        else
        {
            husbd->CEPINTSTS = USBD_CEPINTSTS_TXPKIF_Msk;
            husbd->CEPINTEN = (USBD_CEPINTEN_TXPKIEN_Msk | USBD_CEPINTEN_STSDONEIEN_Msk);
        }
        return;
    }

    if (cep_sts & USBD_CEPINTSTS_TXPKIF_Msk)
    {
        ep_state = &g_nuvoton_udc->cep_state[1];
        husbd->CEPINTSTS = USBD_CEPINTSTS_STSDONEIF_Msk;
        husbd->CEPCTL = USB_CEPCTL_NAKCLR;

        if (ep_state->actual_xfer_len != ep_state->xfer_len)
        {
            husbd->CEPINTSTS = USBD_CEPINTSTS_INTKIF_Msk;
            husbd->CEPINTEN = USBD_CEPINTEN_INTKIEN_Msk;
        }
        else
        {
            usbd_event_ep_in_complete_handler(busid, 0x80U, ep_state->actual_xfer_len);
            husbd->CEPINTSTS = USBD_CEPINTSTS_STSDONEIF_Msk;
            husbd->CEPINTEN = (USBD_CEPINTEN_SETUPPKIEN_Msk | USBD_CEPINTEN_STSDONEIEN_Msk);
        }

        husbd->CEPINTSTS = USBD_CEPINTSTS_TXPKIF_Msk;
        return;
    }

    if (cep_sts & USBD_CEPINTSTS_RXPKIF_Msk)
    {
        uint32_t rxcnt = husbd->CEPRXCNT & USBD_CEPRXCNT_RXCNT_Msk;
        uint32_t to_read = 0U;

        husbd->CEPINTSTS = USBD_CEPINTSTS_RXPKIF_Msk;
        ep_state = &g_nuvoton_udc->cep_state[0];

        if ((ep_state->xfer_buf != NULL) && (ep_state->actual_xfer_len < ep_state->xfer_len))
        {
            uint32_t remaining = ep_state->xfer_len - ep_state->actual_xfer_len;
            to_read = MIN(rxcnt, remaining);
            if (to_read > 0U)
            {
                USBD_ReadEpBuffer(ep_state->xfer_buf + ep_state->actual_xfer_len,
                                  &husbd->cep.CEPDAT,
                                  to_read);
                ep_state->actual_xfer_len += to_read;
            }
        }
        if (rxcnt > to_read)
        {
            husbd->CEPCTL = USBD_CEPCTL_FLUSH_Msk;
        }

        if ((ep_state->actual_xfer_len >= ep_state->xfer_len) || (rxcnt < USBD_EP0_MAX_PACKET_SIZE))
        {
            husbd->CEPINTEN = (USBD_CEPINTEN_SETUPPKIEN_Msk | USBD_CEPINTEN_STSDONEIEN_Msk);
            usbd_event_ep_out_complete_handler(busid, 0x00U, ep_state->actual_xfer_len);
        }
        return;
    }

    if (cep_sts & USBD_CEPINTSTS_STSDONEIF_Msk)
    {
        if (g_nuvoton_udc->usbd_set_address_flag == 1U)
        {
            husbd->FADDR = g_nuvoton_udc->dev_addr;
            g_nuvoton_udc->usbd_set_address_flag = 0U;
        }

        if (husbd->CEPINTSTS & USBD_CEPINTSTS_INTKIF_Msk)
        {
            ep_state = &g_nuvoton_udc->cep_state[1];
            if (ep_state->actual_xfer_len == ep_state->xfer_len)
            {
                usbd_event_ep_in_complete_handler(busid, 0x80U, ep_state->actual_xfer_len);
            }
        }

        husbd->CEPINTSTS = USBD_CEPINTSTS_STSDONEIF_Msk;
        husbd->CEPINTEN = USBD_CEPINTEN_SETUPPKIEN_Msk;
        return;
    }

    /* Clear remaining non-data CEP status flags (PING / NAK / STALL / ERR / BUFFULL / BUFEMPTY) */
    husbd->CEPINTSTS = cep_sts;
}

static void nu_usbd_ep_isr(uint8_t busid, USBD_T *husbd, uint32_t int_sts)
{
    EP_Num_t ep_index;
    uint32_t mask;
    USBD_EP_T *periph_ep;
    usb_dc_ep_state *ep_state;

    for (ep_index = PERIPH_EPA, mask = USBD_GINTSTS_EPAIF_Msk, periph_ep = &husbd->EP[PERIPH_EPA], ep_state = &g_nuvoton_udc->ep_state[PERIPH_EPA];
         ep_index < PERIPH_MAX_EP;
         ep_index++, mask <<= 1U, periph_ep++, ep_state++)
    {
        uint32_t ep_int_sts;
        uint8_t ep_addr;

        if ((int_sts & mask) == 0U)
        {
            continue;
        }

        ep_int_sts = periph_ep->EPINTSTS & periph_ep->EPINTEN;
        ep_addr = ep_state->ep_addr;
        periph_ep->EPINTSTS = ep_int_sts;

        if (USB_EP_DIR_IS_IN(ep_addr))
        {
            if (ep_int_sts & USBD_EPINTSTS_BUFEMPTYIF_Msk)
            {
                uint8_t *data_to_transfer = ep_state->xfer_buf + ep_state->actual_xfer_len;
                uint32_t num_to_transfer = MIN(ep_state->xfer_len - ep_state->actual_xfer_len, ep_state->ep_mps);

                ep_state->actual_xfer_len += num_to_transfer;
                if (ep_state->actual_xfer_len == ep_state->xfer_len)
                {
                    periph_ep->EPINTSTS = USBD_EPINTSTS_TXPKIF_Msk;
                    periph_ep->EPINTEN = USBD_EPINTEN_TXPKIEN_Msk;
                }

                USBD_WriteEpBuffer(&periph_ep->ep.EPDAT, data_to_transfer, num_to_transfer);

                if ((periph_ep->EPRSPCTL & USBD_EPRSPCTL_MODE_Msk) == (1U << USBD_EPRSPCTL_MODE_Pos))
                {
                    if (num_to_transfer == 0U)
                    {
                        periph_ep->EPRSPCTL = (periph_ep->EPRSPCTL & USBD_EPRSPCTL_MODE_Msk) | USBD_EPRSPCTL_ZEROLEN_Msk;
                    }
                    else
                    {
                        periph_ep->EPTXCNT = num_to_transfer;
                    }
                }
                else if (num_to_transfer != ep_state->ep_mps)
                {
                    periph_ep->EPRSPCTL = (periph_ep->EPRSPCTL & USBD_EPRSPCTL_MODE_Msk) | USBD_EPRSPCTL_SHORTTXEN_Msk;
                }
            }
            else if (ep_int_sts & USBD_EPINTSTS_TXPKIF_Msk)
            {
                periph_ep->EPINTEN = 0U;
                usbd_event_ep_in_complete_handler(busid, ep_addr, ep_state->actual_xfer_len);
            }
        }
        else if (ep_int_sts & USBD_EPINTSTS_RXPKIF_Msk)
        {
            uint32_t num_transferred = periph_ep->EPDATCNT & USBD_EPDATCNT_DATCNT_Msk;
            uint32_t to_read = 0U;

            if ((ep_state->xfer_buf != NULL) && (ep_state->actual_xfer_len < ep_state->xfer_len))
            {
                uint32_t remaining = ep_state->xfer_len - ep_state->actual_xfer_len;
                to_read = MIN(num_transferred, remaining);
                if (to_read > 0U)
                {
                    USBD_ReadEpBuffer((uint8_t *)ep_state->xfer_buf + ep_state->actual_xfer_len,
                                      &periph_ep->ep.EPDAT,
                                      to_read);
                    ep_state->actual_xfer_len += to_read;
                }
            }
            if (num_transferred > to_read)
            {
                periph_ep->EPRSPCTL = (periph_ep->EPRSPCTL & USBD_EPRSPCTL_MODE_Msk) | USBD_EPRSPCTL_FLUSH_Msk;
            }

            if ((num_transferred < ep_state->ep_mps) || (ep_state->actual_xfer_len >= ep_state->xfer_len))
            {
                periph_ep->EPINTEN = 0U;
                usbd_event_ep_out_complete_handler(busid, ep_addr, ep_state->actual_xfer_len);
            }
        }
    }
}

static void HSUSBDn_IRQHandler(uint8_t busid)
{
    USBD_T *husbd = USBD_HW(busid);
    uint32_t int_sts = husbd->GINTSTS & husbd->GINTEN;

    if (int_sts == 0U)
    {
        return;
    }

    if (int_sts & USBD_GINTSTS_USBIF_Msk)
    {
        nu_usbd_bus_isr(busid, husbd);
        return;
    }

    if (int_sts & USBD_GINTSTS_CEPIF_Msk)
    {
        nu_usbd_cep_isr(busid, husbd);
        return;
    }

    if (int_sts & (((1UL << USBD_MAX_ENDPOINT_NUM) - 1UL) << 2U))
    {
        nu_usbd_ep_isr(busid, husbd, int_sts);
    }
}

static void nu_usbd_isr(int vector, void *param)
{
    RT_UNUSED(vector);
    HSUSBDn_IRQHandler((uint8_t)(uintptr_t)param);
}
