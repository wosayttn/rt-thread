/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(RT_USING_CHERRYUSB)

#include "NuMicro.h"
#include "drv_sys.h"
#include "drv_cherryusb.h"
#include "usb_config.h"
#include "usb_dcache.h"
#include <rthw.h>
#include <rtthread.h>
#include <string.h>

#if defined(RT_CHERRYUSB_DEVICE)
#include "usbd_core.h"
#if defined(RT_CHERRYUSB_DEVICE_MSC)
#include "usbd_msc.h"
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#endif
#include "usb_dwc2_param.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#endif

#if defined(RT_CHERRYUSB_HOST)
#include "usbh_core.h"
#include "usb_hc.h"
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.cherryusb"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/
#if defined(RT_CHERRYUSB_DEVICE)
static void nu_hsusbd_isr(int vector, void *param);
#endif
#if defined(RT_CHERRYUSB_HOST)
static void nu_ehci_isr(int vector, void *param);
#endif
static int nu_cherryusb_start_stacks(void);

/* Static Variables ----------------------------------------------------------*/
#if defined(RT_CHERRYUSB_HOST)
static rt_bool_t s_usbh_started = RT_FALSE;
#endif
#if defined(RT_CHERRYUSB_DEVICE)
static rt_bool_t s_usbd_started = RT_FALSE;
static rt_bool_t s_usbd_default_active = RT_FALSE;
#endif

/* Functions Implementation --------------------------------------------------*/
#if defined(CONFIG_USB_DCACHE_ENABLE)
void usb_dcache_clean(uintptr_t addr, size_t size)
{
    if (addr != 0U && size > 0U)
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, (void *)addr, (int)size);
    }
}

void usb_dcache_invalidate(uintptr_t addr, size_t size)
{
    if (addr != 0U && size > 0U)
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, (void *)addr, (int)size);
    }
}

void usb_dcache_flush(uintptr_t addr, size_t size)
{
    if (addr != 0U && size > 0U)
    {
        rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)addr, (int)size);
    }
}
#endif

#if defined(RT_CHERRYUSB_DEVICE)

static void nu_hsusbd_isr(int vector, void *param)
{
    uint8_t busid = (uint8_t)(uintptr_t)param;

    RT_UNUSED(vector);
    USBD_IRQHandler(busid);
}

void usb_dc_low_level_init(uint8_t busid)
{
    int timeout = 1000;

    rt_hw_interrupt_mask(HSUSBD_IRQn);

    CLK_EnableModuleClock(HSUSBD_MODULE);
    SYS_ResetModule(HSUSBD_RST);

    SYS->USBPMISCR &= ~(SYS_USBPMISCR_PHY0POR_Msk | SYS_USBPMISCR_PHY0SUSPEND_Msk | SYS_USBPMISCR_PHY0COMN_Msk);
    SYS->USBPMISCR |= SYS_USBPMISCR_PHY0SUSPEND_Msk;

    while ((SYS->USBPMISCR & SYS_USBPMISCR_PHY0DEVCKSTB_Msk) != SYS_USBPMISCR_PHY0DEVCKSTB_Msk)
    {
        if (--timeout <= 0)
        {
            LOG_E("HSUSBD PHY0 clock timeout (USBPMISCR=0x%08x)", SYS->USBPMISCR);
            break;
        }
        rt_hw_us_delay(100);
    }

    rt_hw_interrupt_install(HSUSBD_IRQn, nu_hsusbd_isr, (void *)(uintptr_t)busid, "hsusbd");
    rt_hw_interrupt_umask(HSUSBD_IRQn);
}

void usb_dc_low_level_deinit(uint8_t busid)
{
    RT_UNUSED(busid);

    rt_hw_interrupt_mask(HSUSBD_IRQn);
    SYS_ResetModule(HSUSBD_RST);
    CLK_DisableModuleClock(HSUSBD_MODULE);
}

void dwc2_get_user_params(uint32_t reg_base, struct dwc2_user_params *params)
{
    uint16_t reset_rx;
    uint16_t reset_tx0;
    uint8_t i;

    rt_memset(params, 0, sizeof(struct dwc2_user_params));
    params->phy_type = DWC2_PHY_TYPE_PARAM_UTMI;
    params->phy_utmi_width = 8;
    params->device_dma_enable = false;
    params->device_dma_desc_enable = false;

    reset_rx = (uint16_t)(inp32((uintptr_t)reg_base + 0x24UL) & 0xFFFFU);
    reset_tx0 = (uint16_t)((inp32((uintptr_t)reg_base + 0x28UL) >> 16) & 0xFFFFU);

    params->device_rx_fifo_size = (reset_rx > 0U && reset_rx < 256U) ? reset_rx : 256U;
    params->device_tx_fifo_size[0] = (reset_tx0 > 0U && reset_tx0 < 64U) ? reset_tx0 : 64U;

    for (i = 1U; i <= 8U; i++)
    {
        uint16_t reset_tx = (uint16_t)((inp32((uintptr_t)reg_base + 0x104UL + ((uintptr_t)(i - 1U) * 4UL)) >> 16) & 0xFFFFU);
        params->device_tx_fifo_size[i] = (reset_tx > 0U && reset_tx < 256U) ? reset_tx : 256U;
    }
}

void usbd_dwc2_delay_ms(uint8_t ms)
{
    rt_hw_us_delay((rt_uint32_t)ms * 1000U);
}

uint32_t usbd_dwc2_get_system_clock(void)
{
    return CLK_GetSYSCLK1Freq();
}

#endif /* RT_CHERRYUSB_DEVICE */

rt_err_t nu_cherryusb_usbd_stop(uint8_t busid)
{
#if defined(RT_CHERRYUSB_DEVICE) && (defined(BSP_USING_USBD) || defined(BSP_USING_HSUSBD))
    if (busid >= CONFIG_USBDEV_MAX_BUS)
    {
        return -RT_EINVAL;
    }

    if (s_usbd_started)
    {
        rt_hw_interrupt_mask(HSUSBD_IRQn);
        rt_hw_dmb();
#if defined(RT_CHERRYUSB_DEVICE_MSC)
        usbd_msc_stop_thread(busid);
#endif
        if (usbd_deinitialize(busid) != 0)
        {
            return -RT_ERROR;
        }
        s_usbd_started = RT_FALSE;
        s_usbd_default_active = RT_FALSE;
        rt_thread_mdelay(100);
    }

    return RT_EOK;
#else
    RT_UNUSED(busid);
    return -RT_ENOSYS;
#endif
}

void nu_cherryusb_usbd_mark_started(rt_bool_t started)
{
#if defined(RT_CHERRYUSB_DEVICE)
    s_usbd_started = started ? RT_TRUE : RT_FALSE;
    if (!s_usbd_started)
    {
        s_usbd_default_active = RT_FALSE;
    }
#else
    RT_UNUSED(started);
#endif
}

rt_err_t nu_cherryusb_usbd_restore_default(void)
{
#if defined(RT_CHERRYUSB_DEVICE) && (defined(BSP_USING_USBD) || defined(BSP_USING_HSUSBD))
    if (!s_usbd_started)
    {
#if defined(RT_CHERRYUSB_DEVICE_TEMPLATE_CDC_ACM)
        extern void cdc_acm_init(uint8_t busid, uintptr_t reg_base);
        cdc_acm_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_CDC_ACM_CHARDEV)
        extern void cdc_acm_chardev_init(uint8_t busid, uintptr_t reg_base);
        cdc_acm_chardev_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_HID_MOUSE)
        extern void hid_mouse_init(uint8_t busid, uintptr_t reg_base);
        hid_mouse_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_HID_KEYBOARD)
        extern void hid_keyboard_init(uint8_t busid, uintptr_t reg_base);
        hid_keyboard_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_HID_CUSTOM)
        extern void hid_custom_init(uint8_t busid, uintptr_t reg_base);
        hid_custom_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_MSC) || defined(RT_CHERRYUSB_DEVICE_TEMPLATE_MSC_BLKDEV)
        extern void msc_ram_init(uint8_t busid, uintptr_t reg_base);
        msc_ram_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_CDC_ACM_MSC)
        extern void cdc_acm_msc_init(uint8_t busid, uintptr_t reg_base);
        cdc_acm_msc_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_CDC_RNDIS)
        extern void cdc_rndis_init(uint8_t busid, uintptr_t reg_base);
        cdc_rndis_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_CDC_ECM)
        extern void cdc_ecm_init(uint8_t busid, uintptr_t reg_base);
        cdc_ecm_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_WINUSBV1)
        extern void winusbv1_init(uint8_t busid, uintptr_t reg_base);
        winusbv1_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_WINUSBV2)
        extern void winusbv2_init(uint8_t busid, uintptr_t reg_base);
        winusbv2_init(0, (uintptr_t)HSUSBD_BASE);
        s_usbd_started = RT_TRUE;
        s_usbd_default_active = RT_TRUE;
#endif
    }

    return RT_EOK;
#else
    return -RT_ENOSYS;
#endif
}

#if defined(RT_CHERRYUSB_HOST)

static void nu_ehci_isr(int vector, void *param)
{
    uint8_t busid = (uint8_t)(uintptr_t)param;

    RT_UNUSED(vector);
    USBH_IRQHandler(busid);
}

void usb_hc_low_level_init(struct usbh_bus *bus)
{
    int timeout = 100;

    if (bus == RT_NULL)
    {
        return;
    }

    SYS->MISCFCR0 &= ~SYS_MISCFCR0_UHOVRCURH_Msk;

    if (bus->hcd.reg_base == (uintptr_t)HSUSBH0_BASE)
    {
        rt_hw_interrupt_mask(HSUSBH0_IRQn);

        CLK_EnableModuleClock(HUSBH0_MODULE);
        SYS_ResetModule(HSUSBH0_RST);

        SYS->USBPMISCR &= ~(SYS_USBPMISCR_PHY0POR_Msk | SYS_USBPMISCR_PHY0COMN_Msk);
        rt_thread_mdelay(20);
        SYS->USBPMISCR |= (SYS_USBPMISCR_PHY0SUSPEND_Msk | SYS_USBPMISCR_PHY0COMN_Msk);

        while ((SYS->USBPMISCR & SYS_USBPMISCR_PHY0HSTCKSTB_Msk) == 0U)
        {
            rt_thread_mdelay(1);
            if (--timeout <= 0)
            {
                LOG_E("USBH0 PHY0 reset failed (USBPMISCR=0x%08x)", SYS->USBPMISCR);
                return;
            }
        }

        rt_hw_interrupt_install(HSUSBH0_IRQn, nu_ehci_isr, (void *)(uintptr_t)bus->hcd.hcd_id, "ehci0");
        rt_hw_interrupt_umask(HSUSBH0_IRQn);
    }
    else if (bus->hcd.reg_base == (uintptr_t)HSUSBH1_BASE)
    {
        rt_hw_interrupt_mask(HSUSBH1_IRQn);

        CLK_EnableModuleClock(HUSBH1_MODULE);
        SYS_ResetModule(HSUSBH1_RST);

        SYS->USBPMISCR &= ~(SYS_USBPMISCR_PHY1POR_Msk | SYS_USBPMISCR_PHY1COMN_Msk);
        rt_thread_mdelay(20);
        SYS->USBPMISCR |= (SYS_USBPMISCR_PHY1SUSPEND_Msk | SYS_USBPMISCR_PHY1COMN_Msk);

        while ((SYS->USBPMISCR & SYS_USBPMISCR_PHY1HSTCKSTB_Msk) == 0U)
        {
            rt_thread_mdelay(1);
            if (--timeout <= 0)
            {
                LOG_E("USBH1 PHY1 reset failed (USBPMISCR=0x%08x)", SYS->USBPMISCR);
                return;
            }
        }

        rt_hw_interrupt_install(HSUSBH1_IRQn, nu_ehci_isr, (void *)(uintptr_t)bus->hcd.hcd_id, "ehci1");
        rt_hw_interrupt_umask(HSUSBH1_IRQn);
    }
}

void usb_hc_low_level2_init(struct usbh_bus *bus)
{
    RT_UNUSED(bus);
}

void usb_hc_low_level_deinit(struct usbh_bus *bus)
{
    if (bus == RT_NULL)
    {
        return;
    }

    if (bus->hcd.reg_base == (uintptr_t)HSUSBH0_BASE)
    {
        rt_hw_interrupt_mask(HSUSBH0_IRQn);
        SYS_ResetModule(HSUSBH0_RST);
        CLK_DisableModuleClock(HUSBH0_MODULE);
    }
    else if (bus->hcd.reg_base == (uintptr_t)HSUSBH1_BASE)
    {
        rt_hw_interrupt_mask(HSUSBH1_IRQn);
        SYS_ResetModule(HSUSBH1_RST);
        CLK_DisableModuleClock(HUSBH1_MODULE);
    }
}

uint8_t usbh_get_port_speed(struct usbh_bus *bus, const uint8_t port)
{
    RT_UNUSED(bus);
    RT_UNUSED(port);

    return USB_SPEED_HIGH;
}

#endif /* RT_CHERRYUSB_HOST */

/* Other Implementations (e.g., MSH commands) --------------------------------*/
static int nu_cherryusb_start_stacks(void)
{
#if defined(RT_CHERRYUSB_HOST)
    if (!s_usbh_started)
    {
        uint8_t busid = 0;

#if defined(BSP_USING_HSUSBH0) && !defined(BSP_USING_USBD) && !defined(BSP_USING_HSUSBD)
        if (busid < CONFIG_USBHOST_MAX_BUS)
        {
            if (usbh_initialize(busid, (uintptr_t)HSUSBH0_BASE, RT_NULL) == 0)
            {
                busid++;
                s_usbh_started = RT_TRUE;
            }
        }
#endif
#if defined(BSP_USING_HSUSBH1) || (!defined(BSP_USING_HSUSBH0) && (defined(BSP_USING_HSUSBH) || defined(BSP_USING_USBH)))
        if (busid < CONFIG_USBHOST_MAX_BUS)
        {
            if (usbh_initialize(busid, (uintptr_t)HSUSBH1_BASE, RT_NULL) == 0)
            {
                busid++;
                s_usbh_started = RT_TRUE;
            }
        }
#endif
        RT_UNUSED(busid);
    }
#endif /* RT_CHERRYUSB_HOST */

#if defined(RT_CHERRYUSB_DEVICE) && (defined(BSP_USING_USBD) || defined(BSP_USING_HSUSBD))
    (void)nu_cherryusb_usbd_restore_default();
#endif /* RT_CHERRYUSB_DEVICE */

    return 0;
}
INIT_APP_EXPORT(nu_cherryusb_start_stacks);

#if defined(RT_USING_FINSH)
static void cherryusb_init(void)
{
    nu_cherryusb_start_stacks();
}
MSH_CMD_EXPORT_ALIAS(cherryusb_init, nu_cherryusb_init, start cherryusb stack);

static void cherryusb_test(void)
{
#if defined(RT_CHERRYUSB_DEVICE) && (defined(BSP_USING_USBD) || defined(BSP_USING_HSUSBD)) && defined(RT_CHERRYUSB_DEVICE_TEMPLATE_HID_MOUSE)
    extern void hid_mouse_test(uint8_t busid);
    int wait_cnt = 30;

    if (!s_usbd_default_active)
    {
        LOG_W("Default HID Mouse USBD template is not active (stop custom USBD mode first).");
        return;
    }

    while (!usb_device_is_configured(0) && wait_cnt-- > 0)
    {
        rt_thread_mdelay(100);
    }

    if (!usb_device_is_configured(0))
    {
        LOG_W("HS USB device not configured yet. Please check cable connection or run 'nu_cherryusb_init'.");
    }
    else
    {
        LOG_I("CherryUSB Device HS stack HID Mouse TEST");
        hid_mouse_test(0);
    }
#endif
}
MSH_CMD_EXPORT_ALIAS(cherryusb_test, nu_cherryusb_test, test cherryusb device stack);
#endif /* RT_USING_FINSH */

#endif /* defined(RT_USING_CHERRYUSB) */
