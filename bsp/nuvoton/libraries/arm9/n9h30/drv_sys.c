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
#define SYS_MAX_INT_SOURCE 62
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

void rt_hw_interrupt_set_priority(int vector, int int_type_level)
{
    if ((vector < SYS_MIN_INT_SOURCE) || (vector > SYS_MAX_INT_SOURCE))
    {
        return;
    }

    sysSetInterruptPriorityLevel((IRQn_Type)vector, (UINT32)int_type_level);
}

void rt_interrupt_dispatch(rt_uint32_t fiq_irq)
{
    rt_isr_handler_t isr_func;
    volatile rt_uint32_t m_iper, m_isnr;
    void *param;

    RT_UNUSED(fiq_irq);

    /* Get irq number */
    m_iper = (inpw(REG_AIC_IPER) >> 2) & 0x3FUL;
    m_isnr = inpw(REG_AIC_ISNR) & 0x3FUL;

    if ((m_isnr >= SYS_MIN_INT_SOURCE) && (m_isnr <= SYS_MAX_INT_SOURCE) && (m_iper == m_isnr))
    {
        /* Get interrupt service routine */
        isr_func = irq_desc[m_isnr].handler;
        param = irq_desc[m_isnr].param;

#ifdef RT_USING_INTERRUPT_INFO
        irq_desc[m_isnr].counter++;
#endif

        /* Turn to interrupt service routine */
        if (isr_func != RT_NULL)
        {
            isr_func((int)m_isnr, param);
        }
    }

    /* Acknowledge AIC end of service */
    outpw(REG_AIC_EOSCR, 1);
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
        rt_hw_interrupt_install(i, rt_hw_interrupt_dummy_handler, RT_NULL, "dummy");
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
        irq_desc[vector].handler = handler;
        irq_desc[vector].param = param;
#ifdef RT_USING_INTERRUPT_INFO
        rt_snprintf(irq_desc[vector].name, RT_NAME_MAX, "%s", (name != RT_NULL) ? name : "irq");
        irq_desc[vector].counter = 0;
#else
        RT_UNUSED(name);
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
    if ((vector < SYS_MIN_INT_SOURCE) || (vector > SYS_MAX_INT_SOURCE))
    {
        return;
    }

    sysSetInterruptType((IRQn_Type)vector, (UINT32)type);
}

static void nu_sys_any_go(void)
{
#if defined(__ARMCC_VERSION)
    extern rt_uint32_t Entry_Point;
    volatile rt_uint32_t *ep_addr = &Entry_Point;
#elif defined(__GNUC__)
    extern rt_uint32_t system_vectors;
    volatile rt_uint32_t *ep_addr = &system_vectors;
#else
#error "Unsupported toolchain"
#endif
    /* Copy all ARM926EJ-S exception vectors to 0x0 from Entry_Point. */
    volatile rt_uint32_t *excep_addr = (volatile rt_uint32_t *)0x0;
    int i;

    if (excep_addr == ep_addr)
    {
        return;
    }

    for (i = 0; i < 0x10; i++)
    {
        excep_addr[i] = ep_addr[i];
    }

#if defined(__CC_ARM)
    {
        register rt_uint32_t zero = 0;
        __asm volatile { mcr p15, 0, zero, c7, c5, 0 }
    }
#elif defined(__GNUC__)
    {
        rt_uint32_t zero = 0;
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

    /* Disable all interrupt channels */
    outpw(REG_AIC_MDCR, 0xFFFFFFFFUL);
    outpw(REG_AIC_MDCRH, 0xFFFFFFFFUL);
    outpw(REG_AIC_EOSCR, 1UL);

    nu_sys_any_go();

    /* Close WDT first, to avoid WDT timer enabled by IBR causing timeout reset. */
    WDT_Close();
}

void nu_clock_base_init(void)
{
    nu_sys_ipclk_enable(CPUCKEN);
    nu_sys_ipclk_enable(HCLKCKEN);
    nu_sys_ipclk_enable(HCLK1CKEN);
    nu_sys_ipclk_enable(HCLK3CKEN);
    nu_sys_ipclk_enable(HCLK4CKEN);
    nu_sys_ipclk_enable(PCLKCKEN);
    nu_sys_ipclk_enable(SRAMCKEN);
    nu_sys_ipclk_enable(DDRCKEN);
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

void nu_sys_ip_reset(E_SYS_IPRST ip_rst_idx)
{
    rt_uint32_t reg_addr;
    rt_uint32_t reg_bit;
    rt_base_t level;

    if (((int)ip_rst_idx < 0) || (ip_rst_idx >= SYS_IPRST_CNT))
    {
        return;
    }

    reg_addr = REG_SYS_AHBIPRST + (4UL * ((rt_uint32_t)ip_rst_idx / 32UL));
    reg_bit = (rt_uint32_t)ip_rst_idx % 32UL;

    /* Enter critical section */
    level = rt_hw_interrupt_disable();

    /* Enable IP reset */
    outpw(reg_addr, inpw(reg_addr) | (1UL << reg_bit));

    /* Disable IP reset */
    outpw(reg_addr, inpw(reg_addr) & ~(1UL << reg_bit));

    /* Wait until reset completes */
    while (inpw(reg_addr) & (1UL << reg_bit))
    {
    }

    /* Leave critical section */
    rt_hw_interrupt_enable(level);
}

static void _nu_sys_ipclk(E_SYS_IPCLK ip_clk_idx, rt_bool_t enable)
{
    rt_uint32_t reg_addr;
    rt_uint32_t reg_bit;
    rt_base_t level;

    if (((int)ip_clk_idx < 0) || (ip_clk_idx >= SYS_IPCLK_CNT))
    {
        return;
    }

    reg_addr = REG_CLK_HCLKEN + (4UL * ((rt_uint32_t)ip_clk_idx / 32UL));
    reg_bit = (rt_uint32_t)ip_clk_idx % 32UL;

    /* Enter critical section */
    level = rt_hw_interrupt_disable();

    if (enable)
    {
        /* Enable IP CLK */
        outpw(reg_addr, inpw(reg_addr) | (1UL << reg_bit));
    }
    else
    {
        /* Disable IP CLK */
        outpw(reg_addr, inpw(reg_addr) & ~(1UL << reg_bit));
    }

    /* Leave critical section */
    rt_hw_interrupt_enable(level);
}

void nu_sys_ipclk_enable(E_SYS_IPCLK ip_clk_idx)
{
    _nu_sys_ipclk(ip_clk_idx, RT_TRUE);
}

void nu_sys_ipclk_disable(E_SYS_IPCLK ip_clk_idx)
{
    _nu_sys_ipclk(ip_clk_idx, RT_FALSE);
}

E_SYS_USB0_ID nu_sys_usb0_role(void)
{
    /* Check Role on USB0 dual-role port: [17] USB0_IDS (0=Device, 1=Host). */
    return ((inpw(REG_SYS_MISCISR) & (1UL << 17)) != 0UL) ? USB0_ID_HOST : USB0_ID_DEVICE;
}

#ifdef RT_USING_FINSH

#include <finsh.h>

#ifdef FINSH_USING_MSH
static int cmd_reset(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);
    rt_hw_cpu_reset();
    return 0;
}
MSH_CMD_EXPORT_ALIAS(cmd_reset, reset, restart the system);

static int cmd_shutdown(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);
    rt_hw_cpu_shutdown();
    return 0;
}
MSH_CMD_EXPORT_ALIAS(cmd_shutdown, shutdown, shutdown the system);

static int nu_clocks(int argc, char **argv)
{
    RT_UNUSED(argc);
    RT_UNUSED(argv);

    rt_kprintf("SYS_UPLL = %u MHz\n", (unsigned int)sysGetClock(SYS_UPLL));
    rt_kprintf("SYS_APLL = %u MHz\n", (unsigned int)sysGetClock(SYS_APLL));
    rt_kprintf("SYS_SYSTEM = %u MHz\n", (unsigned int)sysGetClock(SYS_SYSTEM));
    rt_kprintf("SYS_HCLK1 = %u MHz\n", (unsigned int)sysGetClock(SYS_HCLK1));
    rt_kprintf("SYS_HCLK234 = %u MHz\n", (unsigned int)sysGetClock(SYS_HCLK234));
    rt_kprintf("SYS_PCLK = %u MHz\n", (unsigned int)sysGetClock(SYS_PCLK));
    rt_kprintf("SYS_CPU = %u MHz\n", (unsigned int)sysGetClock(SYS_CPU));

    rt_kprintf("CLK_HCLKEN = %08lX\n", (unsigned long)inpw(REG_CLK_HCLKEN));
    rt_kprintf("CLK_PCLKEN0 = %08lX\n", (unsigned long)inpw(REG_CLK_PCLKEN0));
    rt_kprintf("CLK_PCLKEN1 = %08lX\n", (unsigned long)inpw(REG_CLK_PCLKEN1));

    return 0;
}
MSH_CMD_EXPORT(nu_clocks, Get all system clocks);

#ifdef RT_USING_INTERRUPT_INFO
static int list_interrupt(int argc, char **argv)
{
    int i;

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    for (i = SYS_MIN_INT_SOURCE; i <= SYS_MAX_INT_SOURCE; i++)
    {
        if (irq_desc[i].handler != rt_hw_interrupt_dummy_handler)
        {
            rt_kprintf("[%d] %s: %lu\n", i, irq_desc[i].name, (unsigned long)irq_desc[i].counter);
        }
    }

    return 0;
}
MSH_CMD_EXPORT(list_interrupt, list registered interrupts);
#endif

static int devmem(int argc, char *argv[])
{
    unsigned int addr;
    unsigned int value = 0;
    rt_bool_t is_write = RT_FALSE;

    if ((argc < 2) || (argc > 3))
    {
        goto exit_devmem;
    }

    if (argc == 3)
    {
        if (sscanf(argv[2], "0x%x", &value) != 1)
        {
            goto exit_devmem;
        }
        is_write = RT_TRUE;
    }

    if ((sscanf(argv[1], "0x%x", &addr) != 1) || ((addr & 0x3U) != 0U))
    {
        goto exit_devmem;
    }

    if (is_write)
    {
        *((volatile rt_uint32_t *)(rt_ubase_t)addr) = value;
    }
    LOG_I("0x%08lX", (unsigned long)(*((volatile rt_uint32_t *)(rt_ubase_t)addr)));

    return RT_EOK;

exit_devmem:
    rt_kprintf("Read: nu_devmem <physical address in hex>\n");
    rt_kprintf("Write: nu_devmem <physical address in hex> <value in hex format>\n");
    return -RT_EINVAL;
}
MSH_CMD_EXPORT_ALIAS(devmem, nu_devmem, dump device registers);

static int devmem2(int argc, char *argv[])
{
    unsigned int addr;
    int parsed_cnt = 1;
    rt_uint32_t word_count = 1;
    rt_uint32_t i;

    if ((argc < 2) || (argc > 3))
    {
        goto exit_devmem;
    }

    if (argc == 3)
    {
        if ((sscanf(argv[2], "%d", &parsed_cnt) != 1) || (parsed_cnt <= 0))
        {
            goto exit_devmem;
        }
        word_count = (rt_uint32_t)parsed_cnt;
    }

    if ((sscanf(argv[1], "0x%x", &addr) != 1) || ((addr & 0x3U) != 0U))
    {
        goto exit_devmem;
    }

    for (i = 0; i < word_count; i++)
    {
        rt_uint32_t cur = addr + (i * 4U);
        rt_kprintf("0x%08lX: 0x%08lX\n",
                   (unsigned long)cur,
                   (unsigned long)(*((volatile rt_uint32_t *)(rt_ubase_t)cur)));
    }

    return RT_EOK;

exit_devmem:
    rt_kprintf("nu_devmem2: <physical address in hex> <count in dec>\n");
    return -RT_EINVAL;
}
MSH_CMD_EXPORT_ALIAS(devmem2, nu_devmem2, dump device registers);

#endif

#endif
