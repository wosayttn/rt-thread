/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "rtconfig.h"
#include "drv_sys.h"
#include "glue_nuvoton.h"
#if defined(RT_CHERRYUSB_HOST)
#include "usbh_core.h"
#endif

#undef LOG_TAG
#define LOG_TAG "cherryusb.msh"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#if defined(SOC_SERIES_NUC980)
#define NU_EHCI_BASE EHCI_BA
#else
#define NU_EHCI_BASE USBH_BA
#endif

#if defined(RT_CHERRYUSB_HOST)
static rt_bool_t s_usbh_started = RT_FALSE;
#endif
#if defined(RT_CHERRYUSB_DEVICE)
static rt_bool_t s_usbd_started = RT_FALSE;
#endif

static int cherryusb_start_stacks(void)
{
#if defined(RT_CHERRYUSB_HOST) && defined(BSP_USING_HSUSBH)
    if (!s_usbh_started)
    {
        LOG_I("CherryUSB EHCI Host stack init @ 0x%08X", (unsigned int)NU_EHCI_BASE);
        if (usbh_initialize(DEF_HC_USBID_HS, NU_EHCI_BASE, RT_NULL) == 0)
        {
            s_usbh_started = RT_TRUE;
        }
        else
        {
            LOG_E("CherryUSB EHCI Host init failed.");
        }
    }
#endif

#if defined(RT_CHERRYUSB_DEVICE) && defined(BSP_USING_HSUSBD)
    if (!s_usbd_started)
    {
#if defined(RT_CHERRYUSB_DEVICE_TEMPLATE_HID_MOUSE)
        extern void hid_mouse_init(uint8_t busid, uintptr_t reg_base);
        LOG_I("CherryUSB HSUSBD HID Mouse init @ 0x%08X", (unsigned int)USBD_BA);
        hid_mouse_init(DEF_DC_USBID_HS, USBD_BA);
        s_usbd_started = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_CDC_ACM)
        extern void cdc_acm_init(uint8_t busid, uintptr_t reg_base);
        LOG_I("CherryUSB HSUSBD CDC ACM init @ 0x%08X", (unsigned int)USBD_BA);
        cdc_acm_init(DEF_DC_USBID_HS, USBD_BA);
        s_usbd_started = RT_TRUE;
#elif defined(RT_CHERRYUSB_DEVICE_TEMPLATE_MSC)
        extern void msc_ram_init(uint8_t busid, uintptr_t reg_base);
        LOG_I("CherryUSB HSUSBD MSC RAM init @ 0x%08X", (unsigned int)USBD_BA);
        msc_ram_init(DEF_DC_USBID_HS, USBD_BA);
        s_usbd_started = RT_TRUE;
#endif
    }
#endif

    return 0;
}
INIT_APP_EXPORT(cherryusb_start_stacks);

static void cherryusb_init(void)
{
    cherryusb_start_stacks();
}
MSH_CMD_EXPORT_ALIAS(cherryusb_init, nu_cherryusb_init, start cherryusb stack);

static void cherryusb_test(void)
{
#if defined(RT_CHERRYUSB_DEVICE) && defined(BSP_USING_HSUSBD) && defined(RT_CHERRYUSB_DEVICE_TEMPLATE_HID_MOUSE)
    extern void hid_mouse_test(uint8_t busid);
    int wait_cnt = 30;

    while (!usb_device_is_configured(DEF_DC_USBID_HS) && wait_cnt--)
    {
        rt_thread_mdelay(100);
    }

    if (!usb_device_is_configured(DEF_DC_USBID_HS))
    {
        LOG_W("HS USB device not configured yet. Please check cable connection or run 'nu_cherryusb_init'.");
    }
    else
    {
        LOG_I("CherryUSB Device HS stack HID Mouse TEST");
        hid_mouse_test(DEF_DC_USBID_HS);
    }
#endif
}
MSH_CMD_EXPORT_ALIAS(cherryusb_test, nu_cherryusb_test, test cherryusb device stack);
