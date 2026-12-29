/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.sys"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#define SYS_MIN_INT_SOURCE 1
#define SYS_MAX_INT_SOURCE 63
#define SYS_NUM_OF_AICREG  16
#define INT_IRQ            0x00
#define INT_FIQ            0x01

extern rt_atomic_t rt_interrupt_nest;

rt_uint32_t rt_interrupt_from_thread, rt_interrupt_to_thread;
rt_uint32_t rt_thread_switch_interrupt_flag;

static struct rt_irq_desc irq_desc[SYS_MAX_INT_SOURCE + 1];

static void rt_hw_interrupt_dummy_handler(int vector, void *param)
{
    RT_UNUSED(vector);
    RT_UNUSED(param);
    RT_ASSERT(0);
}

rt_uint32_t rt_hw_interrupt_get_active(rt_uint32_t fiq_irq)
{
    rt_uint32_t active;

    if (fiq_irq != INT_FIQ)
    {
        active = inpw(REG_AIC_IRQNUM);
    }
    else
    {
        active = inpw(REG_AIC_FIQNUM);
    }

    return active;
}

void rt_hw_interrupt_set_priority(int vector, int IntTypeLevel)
{
    rt_uint32_t _mRegAddr;
    rt_uint32_t shift;

    if ((vector > SYS_MAX_INT_SOURCE) || (vector < SYS_MIN_INT_SOURCE))
    {
        return;
    }

    _mRegAddr = REG_AIC_SRCCTL0 + ((vector / 4) * 4);
    shift = (vector % 4) * 8;
    IntTypeLevel &= 0x7;
    outpw(_mRegAddr, (inpw(_mRegAddr) & ~(0x07 << shift)) | (IntTypeLevel << shift));
}

void rt_hw_interrupt_ack(rt_uint32_t fiq_irq, rt_uint32_t id)
{
    if (fiq_irq != INT_FIQ)
    {
        outpw(REG_AIC_EOIS, 1);
    }
    else
    {
        outpw(REG_AIC_EOFS, 1);
    }
}

void rt_interrupt_dispatch(rt_uint32_t fiq_irq)
{
    rt_isr_handler_t isr_func;
    rt_uint32_t irq;
    void *param;

    /* get irq number */
    irq = rt_hw_interrupt_get_active(fiq_irq);

    if (irq >= SYS_MIN_INT_SOURCE && irq <= SYS_MAX_INT_SOURCE)
    {
        /* get interrupt service routine */
        isr_func = irq_desc[irq].handler;
        param = irq_desc[irq].param;

        if (isr_func != RT_NULL)
        {
            /* turn to interrupt service routine */
            isr_func(irq, param);
        }
#ifdef RT_USING_INTERRUPT_INFO
        irq_desc[irq].counter++;
#endif
    }

    rt_hw_interrupt_ack(fiq_irq, irq);
}

void rt_hw_interrupt_init(void)
{
    int i;

    /* init interrupt nest, and context in thread sp */
    rt_interrupt_nest = 0;
    rt_interrupt_from_thread = 0;
    rt_interrupt_to_thread = 0;
    rt_thread_switch_interrupt_flag = 0;

    for (i = SYS_MIN_INT_SOURCE; i <= SYS_MAX_INT_SOURCE; i++)
    {
        rt_hw_interrupt_install(i, rt_hw_interrupt_dummy_handler, RT_NULL, (char *)"dummy");
        rt_hw_interrupt_mask(i);
    }
}

rt_isr_handler_t rt_hw_interrupt_install(int vector, rt_isr_handler_t handler, void *param, const char *name)
{
    rt_isr_handler_t old_handler = RT_NULL;

    if ((vector < SYS_MIN_INT_SOURCE) || (vector > SYS_MAX_INT_SOURCE))
    {
        return RT_NULL;
    }

    /* Set default priority IRQ_LEVEL_7 */
    rt_hw_interrupt_set_priority(vector, IRQ_LEVEL_7);

    old_handler = irq_desc[vector].handler;
    if (handler != RT_NULL)
    {
        irq_desc[vector].handler = (rt_isr_handler_t)handler;
        irq_desc[vector].param = param;
#ifdef RT_USING_INTERRUPT_INFO
        rt_snprintf(irq_desc[vector].name, RT_NAME_MAX - 1, "%s", name);
        irq_desc[vector].counter = 0;
#endif
    }

    return old_handler;
}

/* Disable interrupt */
void rt_hw_interrupt_mask(int vector)
{
    if ((vector < SYS_MIN_INT_SOURCE) || (vector > SYS_MAX_INT_SOURCE))
    {
        return;
    }

    sysDisableInterrupt((IRQn_Type)vector);
}

void rt_hw_interrupt_umask(int vector)
{
    if ((vector < SYS_MIN_INT_SOURCE) || (vector > SYS_MAX_INT_SOURCE))
    {
        return;
    }

    sysEnableInterrupt((IRQn_Type)vector);
}

/* TYPE
 *  #define LOW_LEVEL_SENSITIVE        0x00
 *  #define HIGH_LEVEL_SENSITIVE       0x40
 *  #define NEGATIVE_EDGE_TRIGGER      0x80
 *  #define POSITIVE_EDGE_TRIGGER      0xC0
 */
void rt_hw_interrupt_set_type(int vector, int type)
{
    rt_uint32_t _mRegAddr;
    rt_uint32_t shift;

    if ((vector > SYS_MAX_INT_SOURCE) || (vector < SYS_MIN_INT_SOURCE))
    {
        return;
    }

    _mRegAddr = REG_AIC_SRCCTL0 + ((vector / 4) * 4);
    shift = (vector % 4) * 8;
    type &= 0xC0;
    outpw(_mRegAddr, (inpw(_mRegAddr) & ~(0xC0 << shift)) | (type << shift));
}

static void nu_sys_any_go(void)
{
#if defined(__ARMCC_VERSION)
    extern uint32_t Entry_Point;
    volatile uint32_t *pu32EPAddr = &Entry_Point;
#elif defined(__GNUC__)
    extern uint32_t system_vectors;
    volatile uint32_t *pu32EPAddr = &system_vectors;
#else
    return;
#endif
    /*
     * Copy all arm926ejs exception entries function address to 0x0 from Entry_Point.
     */
    volatile uint32_t *pu32ExcepAddr = (volatile uint32_t *)0x0;

    if (pu32ExcepAddr == pu32EPAddr)
    {
        return;
    }

    for (int i = 0; i < 0x10; i++)
    {
        pu32ExcepAddr[i] = pu32EPAddr[i];
    }

#if defined(__CC_ARM)
    {
        register rt_uint32_t zero = 0;
        /* Invalidate I-Cache after patching exception vector table at 0x0. */
        __asm volatile { mcr p15, 0, zero, c7, c5, 0 }
    }
#elif defined(__GNUC__)
    {
        rt_uint32_t zero = 0;
        /* Invalidate I-Cache after patching exception vector table at 0x0. */
        __asm__ volatile("mcr p15, 0, %0, c7, c5, 0" : : "r"(zero) : "memory");
    }
#endif
}

void rt_low_level_init(void)
{
    /* Unlock register write-protection once at boot (kept unlocked per system convention). */
    do
    {
        outpw(REG_SYS_REGWPCTL, 0x59UL);
        outpw(REG_SYS_REGWPCTL, 0x16UL);
        outpw(REG_SYS_REGWPCTL, 0x88UL);
    } while (inpw(REG_SYS_REGWPCTL) == 0UL);

    // Disable all interrupt channels
    outpw(REG_AIC_INTDIS0, 0xFFFFFFFF);
    outpw(REG_AIC_INTDIS1, 0xFFFFFFFF);
    outpw(REG_AIC_EOIS, 1); // resetand restart AIC's IRQ processing
    outpw(REG_AIC_EOFS, 1); // resetand restart AIC's IRQ processing

    nu_sys_any_go();

    /* Close WDT first, to avoid WDT timer enabled by IBR timeout reset. */
    WDT_Close();
}

void nu_clock_base_init(void)
{
    nu_sys_ipclk_enable(CPUCKEN);
    nu_sys_ipclk_enable(HCLKCKEN);
    nu_sys_ipclk_enable(HCLK1CKEN);
    nu_sys_ipclk_enable(HCLK3CKEN);
    nu_sys_ipclk_enable(HCLK4CKEN);
    nu_sys_ipclk_enable(PCLK0CKEN);
    nu_sys_ipclk_enable(PCLK1CKEN);
    nu_sys_ipclk_enable(SRAMCKEN);
    nu_sys_ipclk_enable(SDICCKEN);
    nu_sys_ipclk_enable(PCLK2CKEN);
    nu_sys_ipclk_enable(PCLKEN0_Reserved_3);
}

void machine_reset(void)
{
    LOG_I("machine_reset...");
    rt_hw_interrupt_disable();

    nu_sys_ip_reset(CHIPRST);

    while (1);
}

void machine_shutdown(void)
{
    LOG_I("machine_shutdown...");
    rt_hw_interrupt_disable();

    while (1);
}

void nu_sys_ip_reset(E_SYS_IPRST eIPRstIdx)
{
    uint32_t volatile u32IPRSTRegAddr;
    uint32_t u32IPRSTRegBit;
    rt_base_t level;

    if ((int)eIPRstIdx < 0 || eIPRstIdx >= SYS_IPRST_CNT)
    {
        return;
    }

    u32IPRSTRegAddr = REG_SYS_AHBIPRST + (4UL * ((uint32_t)eIPRstIdx / 32U));
    u32IPRSTRegBit = (uint32_t)eIPRstIdx % 32U;

    /* Enter critical section */
    level = rt_hw_interrupt_disable();

    /* Enable IP reset */
    outpw(u32IPRSTRegAddr, inpw(u32IPRSTRegAddr) | (1UL << u32IPRSTRegBit));

    /* Disable IP reset */
    outpw(u32IPRSTRegAddr, inpw(u32IPRSTRegAddr) & ~(1UL << u32IPRSTRegBit));

    /* Wait it done. */
    while (inpw(u32IPRSTRegAddr) & (1UL << u32IPRSTRegBit))
    {
    }

    /* Leave critical section */
    rt_hw_interrupt_enable(level);
}

static void _nu_sys_ipclk(E_SYS_IPCLK eIPClkIdx, uint32_t bEnable)
{
    uint32_t volatile u32IPCLKRegAddr;
    uint32_t u32IPCLKRegBit;
    rt_base_t level;

    if ((int)eIPClkIdx < 0 || eIPClkIdx >= SYS_IPCLK_CNT)
    {
        return;
    }

    u32IPCLKRegAddr = REG_CLK_HCLKEN + (4UL * ((uint32_t)eIPClkIdx / 32U));
    u32IPCLKRegBit = (uint32_t)eIPClkIdx % 32U;

    /* Enter critical section */
    level = rt_hw_interrupt_disable();

    if (bEnable)
    {
        /* Enable IP CLK */
        outpw(u32IPCLKRegAddr, inpw(u32IPCLKRegAddr) | (1UL << u32IPCLKRegBit));
    }
    else
    {
        /* Disable IP CLK */
        outpw(u32IPCLKRegAddr, inpw(u32IPCLKRegAddr) & ~(1UL << u32IPCLKRegBit));
    }

    /* Leave critical section */
    rt_hw_interrupt_enable(level);
}

void nu_sys_ipclk_enable(E_SYS_IPCLK eIPClkIdx)
{
    _nu_sys_ipclk(eIPClkIdx, 1);
}

void nu_sys_ipclk_disable(E_SYS_IPCLK eIPClkIdx)
{
    _nu_sys_ipclk(eIPClkIdx, 0);
}

E_SYS_USB0_ID nu_sys_usb0_role(void)
{
    /* Check Role on USB0 dual-role port. */
    /*
        [17] USB0_IDS
           USB0_ID Status
           0 = USB port 0 used as a USB device port.
           1 = USB port 0 used as a USB host port.
      */
    return ((inpw(REG_SYS_MISCISR) & (1 << 17)) > 0) ? USB0_ID_HOST : USB0_ID_DEVICE;
}

#ifdef RT_USING_FINSH

#include <finsh.h>

#ifdef FINSH_USING_MSH
static int cmd_reset(int argc, char **argv)
{
    rt_hw_cpu_reset();
    return 0;
}
MSH_CMD_EXPORT_ALIAS(cmd_reset, reset, restart the system);

static int cmd_shutdown(int argc, char **argv)
{
    rt_hw_cpu_shutdown();
    return 0;
}
MSH_CMD_EXPORT_ALIAS(cmd_shutdown, shutdown, shutdown the system);

static int nu_clocks(int argc, char **argv)
{
    rt_kprintf("SYS_UPLL = %d MHz\n", sysGetClock(SYS_UPLL));
    rt_kprintf("SYS_APLL = %d MHz\n", sysGetClock(SYS_APLL));
    rt_kprintf("SYS_SYSTEM = %d MHz\n", sysGetClock(SYS_SYSTEM));
    rt_kprintf("SYS_HCLK = %d MHz\n", sysGetClock(SYS_HCLK));
    rt_kprintf("SYS_PCLK01 = %d MHz\n", sysGetClock(SYS_PCLK01));
    rt_kprintf("SYS_PCLK2 = %d MHz\n", sysGetClock(SYS_PCLK2));
    rt_kprintf("SYS_CPU = %d MHz\n", sysGetClock(SYS_CPU));

    rt_kprintf("CLK_HCLKEN = %08X\n", inpw(REG_CLK_HCLKEN));
    rt_kprintf("CLK_PCLKEN0 = %08X\n", inpw(REG_CLK_PCLKEN0));
    rt_kprintf("CLK_PCLKEN1 = %08X\n", inpw(REG_CLK_PCLKEN1));

    rt_kprintf("AIC_INTMSK0 = %08X\n", inpw(REG_AIC_INTMSK0));
    rt_kprintf("AIC_INTMSK1 = %08X\n", inpw(REG_AIC_INTMSK1));

    rt_kprintf("AIC_INTEN0 = %08X\n", inpw(REG_AIC_INTEN0));
    rt_kprintf("AIC_INTEN1 = %08X\n", inpw(REG_AIC_INTEN1));

    rt_kprintf("AIC_INTDIS0 = %08X\n", inpw(REG_AIC_INTDIS0));
    rt_kprintf("AIC_INTDIS1 = %08X\n", inpw(REG_AIC_INTDIS1));

    return 0;
}
MSH_CMD_EXPORT(nu_clocks, Get all system clocks);

#ifdef RT_USING_INTERRUPT_INFO
static int list_interrupt(int argc, char **argv)
{
    int i;

    for (i = SYS_MIN_INT_SOURCE; i <= SYS_MAX_INT_SOURCE; i++)
    {
        if (irq_desc[i].handler != rt_hw_interrupt_dummy_handler)
        {
            rt_kprintf("[%d] %s: %d\n", i, irq_desc[i].name, irq_desc[i].counter);
        }
    }

    return 0;
}
MSH_CMD_EXPORT(list_interrupt, list registered interrupts);
#endif

static int devmem(int argc, char *argv[])
{
    unsigned int u32Addr;
    unsigned int value = 0, mode = 0;

    if (argc < 2 || argc > 3)
    {
        goto exit_devmem;
    }

    if (argc == 3)
    {
        if (sscanf(argv[2], "0x%x", &value) != 1)
        {
            goto exit_devmem;
        }
        mode = 1; /* Write */
    }

    if (sscanf(argv[1], "0x%x", &u32Addr) != 1)
    {
        goto exit_devmem;
    }
    else if (u32Addr & (4U - 1U))
    {
        goto exit_devmem;
    }

    if (mode)
    {
        *((volatile uint32_t *)u32Addr) = value;
    }
    LOG_I("0x%08x", *((volatile uint32_t *)u32Addr));

    return 0;
exit_devmem:
    rt_kprintf("Read: nu_devmem <physical address in hex>\n");
    rt_kprintf("Write: nu_devmem <physical address in hex> <value in hex format>\n");
    return -1;
}
MSH_CMD_EXPORT_ALIAS(devmem, nu_devmem, dump device registers);

static int devmem2(int argc, char *argv[])
{
    unsigned int u32Addr;
    int value = 1;
    unsigned int i, word_count = 1;

    if (argc < 2 || argc > 3)
    {
        goto exit_devmem;
    }

    if (argc == 3)
    {
        if (sscanf(argv[2], "%d", &value) != 1 || value <= 0)
        {
            goto exit_devmem;
        }
        word_count = (unsigned int)value;
    }

    if (sscanf(argv[1], "0x%x", &u32Addr) != 1)
    {
        goto exit_devmem;
    }
    else if (u32Addr & (4U - 1U))
    {
        goto exit_devmem;
    }

    for (i = 0; i < word_count; i++)
    {
        if ((i % 4U) == 0U)
        {
            rt_kprintf("0x%08x:", u32Addr + (i * 4U));
        }
        rt_kprintf(" %08x", *((volatile uint32_t *)(u32Addr + (i * 4U))));
        if (((i % 4U) == 3U) || (i + 1U == word_count))
        {
            rt_kprintf("\n");
        }
    }

    return 0;

exit_devmem:
    rt_kprintf("nu_devmem2: <physical address in hex> <count in dec>\n");
    return -1;
}
MSH_CMD_EXPORT_ALIAS(devmem2, nu_devmem2, dump device registers);

#endif

#endif

