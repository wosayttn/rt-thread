/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "rtconfig.h"
#include "NuMicro.h"
#include "drv_sys.h"
#include "glue_nuvoton.h"
#include <rthw.h>
#include <rtthread.h>
#if defined(RT_CHERRYUSB_HOST)
#include "usbh_core.h"
#include "usb_hc.h"
#endif
#include "usb_dcache.h"

#if defined(BOARD_USING_USB0_HOST) && defined(BSP_USING_HSUSBD)
#error "USB0 Port cannot simultaneously enable BOARD_USING_USB0_HOST and BSP_USING_HSUSBD."
#endif

#undef LOG_TAG
#define LOG_TAG "drv.cherryusb"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define NU_USBH_USBPCR0_OFFSET      (0xC4UL)
#define NU_USBH_USBPCR1_OFFSET      (0xC8UL)
#define NU_OHCI_HCMISCCTRL_OFFSET   (0x204UL)
#define NU_OHCI_HCMISCCTRL_OCAL_MSK (1UL << 3)
#define NU_SYS_MISCFCR_USRHDSEN_MSK (1UL << 11)
#define NU_SYS_PWRON_USBID_HOST_MSK (1UL << 16)

#if defined(CONFIG_USB_DCACHE_ENABLE)
void usb_dcache_clean(uintptr_t addr, size_t size)
{
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, (void *)addr, (int)size);
}

void usb_dcache_invalidate(uintptr_t addr, size_t size)
{
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, (void *)addr, (int)size);
}

void usb_dcache_flush(uintptr_t addr, size_t size)
{
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, (void *)addr, (int)size);
}
#endif

#if defined(RT_CHERRYUSB_HOST)
/* MSH manual init command: usbh_init 0 0xB0015000 */

#if defined(BSP_USING_HSUSBH)
static void nu_ehci_isr(int vector, void *param)
{
    uint8_t busid = (uint8_t)(uintptr_t)param;

    RT_UNUSED(vector);
    USBH_IRQHandler(busid);
}
#endif

void usb_hc_low_level_init(struct usbh_bus *bus)
{
    if (bus == RT_NULL)
    {
        return;
    }
#if defined(BSP_USING_HSUSBH)
    if (bus->hcd.reg_base == EHCI_BA)
    {
        rt_hw_interrupt_mask(IRQ_EHCI);

        /* Enable and reset USBH controller */
        nu_sys_ipclk_enable(USBHCKEN);
        nu_sys_ip_reset(USBHRST);

#if defined(BOARD_USING_USB0_HOST)
        /* Route shared Port 0 PHY to USB Host when Port 0 is configured as Host */
        outpw(REG_SYS_MISCFCR, inpw(REG_SYS_MISCFCR) | NU_SYS_MISCFCR_USRHDSEN_MSK);
        outpw(REG_SYS_PWRON, inpw(REG_SYS_PWRON) | NU_SYS_PWRON_USBID_HOST_MSK);
#endif

        /* Enable UTMI PHY 0 and PHY 1 */
        outpw(EHCI_BA + NU_USBH_USBPCR0_OFFSET, 0x160UL);
        outpw(EHCI_BA + NU_USBH_USBPCR1_OFFSET, 0x520UL);
        rt_thread_mdelay(10);

        /* Configure over-current detection as active-high (prevents false OCA when floating/pulled-up) */
        outpw(OHCI_BA + NU_OHCI_HCMISCCTRL_OFFSET,
              inpw(OHCI_BA + NU_OHCI_HCMISCCTRL_OFFSET) & (~NU_OHCI_HCMISCCTRL_OCAL_MSK));

        /* Install and enable AIC EHCI interrupt */
        rt_hw_interrupt_install(IRQ_EHCI, nu_ehci_isr, (void *)(uintptr_t)bus->hcd.hcd_id, "ehci");
        rt_hw_interrupt_set_priority(IRQ_EHCI, IRQ_LEVEL_1);
        rt_hw_interrupt_umask(IRQ_EHCI);
    }
#endif
}

void usb_hc_low_level_deinit(struct usbh_bus *bus)
{
    if (bus == RT_NULL)
    {
        return;
    }
#if defined(BSP_USING_HSUSBH)
    if (bus->hcd.reg_base == EHCI_BA)
    {
        rt_hw_interrupt_mask(IRQ_EHCI);
        nu_sys_ipclk_disable(USBHCKEN);
    }
#endif
}

uint8_t usbh_get_port_speed(struct usbh_bus *bus, const uint8_t port)
{
    RT_UNUSED(bus);
    RT_UNUSED(port);

    return USB_SPEED_HIGH;
}
#endif /* RT_CHERRYUSB_HOST */

#if defined(RT_CHERRYUSB_DEVICE)
void usb_dc_low_level_init(uint8_t busid)
{
#if defined(BSP_USING_HSUSBD)
    if (busid == DEF_DC_USBID_HS)
    {
        rt_hw_interrupt_mask(IRQ_UDC);

        /* Ensure Port 0 PHY is routed to USBD rather than USBH */
        outpw(REG_SYS_MISCFCR, inpw(REG_SYS_MISCFCR) & (~NU_SYS_MISCFCR_USRHDSEN_MSK));
        outpw(REG_SYS_PWRON, inpw(REG_SYS_PWRON) & (~NU_SYS_PWRON_USBID_HOST_MSK));

        /* Select GPE11 as USB0_VBUSVLD */
        outpw(REG_SYS_GPE_MFPH, (inpw(REG_SYS_GPE_MFPH) & (~0x0000F000UL)) | 0x00001000UL);

        /* Enable USBD clock and reset controller */
        nu_sys_ipclk_enable(USBDCKEN);
        nu_sys_ip_reset(USBDRST);
    }
#endif
}

void usb_dc_low_level_deinit(uint8_t busid)
{
#if defined(BSP_USING_HSUSBD)
    if (busid == DEF_DC_USBID_HS)
    {
        rt_hw_interrupt_mask(IRQ_UDC);
        nu_sys_ipclk_disable(USBDCKEN);
    }
#endif
}
#endif /* RT_CHERRYUSB_DEVICE */
