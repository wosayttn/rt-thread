/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(USE_MA35_AARCH64)

#include "NuMicro.h"
#include "drv_common.h"
#include "board.h"
#include "drv_uart.h"
#include "drv_sspcc.h"
#include "drv_ssmcc.h"
#include "drv_umctl2.h"

#include <rthw.h>
#include <rtthread.h>
#include <mmu.h>
#include <mm_aspace.h>
#include <mm_page.h>
#include <gic.h>
#include <gtimer.h>
#include <cpuport.h>
#include <interrupt.h>
#include <stdarg.h>
#include <string.h>
#if defined(RT_USING_SMP) && defined(RT_USING_DEVICE)
#include <smp_call.h>
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.common"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

#ifndef ARCH_INIT_PAGE_SIZE
#define ARCH_INIT_PAGE_SIZE     0x200000UL
#endif

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/
static void idle_wfi(void);

extern size_t MMUTable[];
extern void rt_hw_vector_init(void);
extern void ma35_tzs_unlock(void);

extern void nu_clock_dump(void);
extern void nu_clock_raise(void);
extern void nu_clock_init(void);
extern void nu_chipcfg_dump(void);
extern uint32_t nu_chipcfg_ddrsize(void);

#if defined(RT_USING_SMP)
extern volatile rt_uint64_t rt_secondary_cpu_boot_addr;
extern void _secondary_cpu_entry(void);
#endif

/* Static Variables ----------------------------------------------------------*/
/*
 * 2MB-aligned AArch64 static kernel memory map:
 *   0x024000000 .. 0x07FFFFFFF : SRAM0A/SRAM1, Peripherals, GIC, EBI (DEVICE_MEM)
 *   0x080000000 .. 0x0803FFFFF : First 4MB DDR for RTP M4 / shared IPC (NORMAL_NOCACHE_MEM)
 *   0x080400000 .. 0x0FFFFFFFF : Cacheable DDR up to 2GB (NORMAL_MEM)
 *   0x180000000 .. 0x1FFFFFFFF : Non-cacheable 2GB DDR alias PA + 0x100000000 (NORMAL_NOCACHE_MEM)
 */
struct mem_desc platform_mem_desc[] =
{
    {0x24000000UL,  0x7FFFFFFFUL,  0x24000000UL, DEVICE_MEM,         {0}},
    {0x80000000UL,  0x803FFFFFUL,  0x80000000UL, NORMAL_NOCACHE_MEM, {0}},
    {0x80400000UL,  0xFFFFFFFFUL,  0x80400000UL, NORMAL_MEM,         {0}},
    {0x180000000UL, 0x1FFFFFFFFUL, 0x80000000UL, NORMAL_NOCACHE_MEM, {0}},
};
const rt_uint32_t platform_mem_desc_size = sizeof(platform_mem_desc) / sizeof(platform_mem_desc[0]);

static rt_uint8_t s_mmu_page_pool[ARCH_INIT_PAGE_SIZE]
    __attribute__((aligned(4096), section(".bss.noclean.page_pool")));

/* Functions Implementation --------------------------------------------------*/
rt_ubase_t platform_get_gic_dist_base(void)
{
    return (rt_ubase_t)GIC_DISTRIBUTOR_BASE;
}

rt_ubase_t platform_get_gic_cpu_base(void)
{
    return (rt_ubase_t)GIC_INTERFACE_BASE;
}

rt_uint32_t nu_cpu_dcache_line_size(void)
{
    rt_uint64_t ctr = 0;

    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    return 4U << ((ctr >> 16) & 0xFU);
}

void rt_hw_us_delay(rt_uint32_t us)
{
    rt_uint64_t start;
    rt_uint64_t ticks;
    rt_uint64_t freq = rt_hw_get_gtimer_frq();

    ticks = ((rt_uint64_t)us * freq) / 1000000ULL;
    start = rt_hw_get_cntpct_val();
    while ((rt_hw_get_cntpct_val() - start) < ticks)
    {
        __asm__ volatile("yield" ::: "memory");
    }
}

static void idle_wfi(void)
{
    __asm__ volatile("wfi" ::: "memory");
}

rt_weak void nutool_pincfg_init(void)
{
}

rt_weak void rt_hw_board_init(void)
{
    rt_region_t init_page_region;
#if defined(RT_USING_HEAP)
    uint32_t ddr_size;
    rt_ubase_t heap_end;
#endif

    rt_hw_vector_init();

    /*
     * Initialize MMU first before touching SYS/SSPCC/CLK peripheral registers.
     * Place ioremap at 0xffffd0000000UL (>= 2TB rt_mpr_size and < 48-bit TTBR0 limit).
     */
    rt_hw_mmu_map_init(&rt_kernel_space, (void *)0xffffd0000000UL, 0x10000000UL, MMUTable, 0);

    init_page_region.start = (rt_size_t)s_mmu_page_pool;
    init_page_region.end = (rt_size_t)s_mmu_page_pool + sizeof(s_mmu_page_pool);
    rt_page_init(init_page_region);

    rt_hw_mmu_setup(&rt_kernel_space, platform_mem_desc, (int)platform_mem_desc_size);

    /* Unlock TZS/TZNS/SUBM once over Device-nGnRnE MMU mapping */
    ma35_tzs_unlock();

#if defined(BSP_USING_SSPCC)
    nu_sspcc_init();
#endif

#if defined(BSP_USING_SSMCC)
    nu_ssmcc_init();
#endif

#if defined(BSP_USING_UMCTL2)
    nu_umctl2_init();
#endif

    nu_clock_init();
    nutool_pincfg_init();

#if defined(RT_USING_HEAP)
    ddr_size = nu_chipcfg_ddrsize();
    if (ddr_size > 0U)
    {
        heap_end = 0x80000000UL + (rt_ubase_t)ddr_size;
        if (heap_end > DDR_LIMIT_SIZE)
        {
            heap_end = DDR_LIMIT_SIZE;
        }
    }
    else
    {
        heap_end = (rt_ubase_t)BOARD_HEAP_END;
    }
    rt_system_heap_init((void *)BOARD_HEAP_START, (void *)heap_end);
#endif

    rt_hw_interrupt_init();

#if defined(BSP_USING_UART)
    rt_hw_uart_init();
#endif

#if defined(RT_USING_CONSOLE) && defined(RT_USING_DEVICE)
    rt_console_set_device(RT_CONSOLE_DEVICE_NAME);
#endif

    nu_clock_raise();

    rt_hw_gtimer_init();
    rt_thread_idle_sethook(idle_wfi);

#if defined(RT_USING_COMPONENTS_INIT)
    rt_components_board_init();
#endif

#if defined(RT_USING_HEAP)
    LOG_I("Heap: Begin@%p, END@%p, SIZE: %lu MB",
          BOARD_HEAP_START,
          (void *)heap_end,
          (unsigned long)((heap_end - (rt_ubase_t)BOARD_HEAP_START) >> 20));
#endif

    nu_chipcfg_dump();
    nu_clock_dump();

#if defined(RT_USING_SMP)
#if defined(RT_USING_DEVICE)
    rt_smp_call_init();
    rt_hw_ipi_handler_install(RT_SMP_CALL_IPI, rt_smp_call_ipi_handler);
    rt_hw_interrupt_umask(RT_SMP_CALL_IPI);
#endif
    rt_hw_ipi_handler_install(RT_SCHEDULE_IPI, rt_scheduler_ipi_handler);
    rt_hw_ipi_handler_install(RT_STOP_IPI, rt_scheduler_ipi_handler);
    rt_hw_interrupt_umask(RT_SCHEDULE_IPI);
    rt_hw_interrupt_umask(RT_STOP_IPI);
#endif
}

#if defined(RT_USING_SMP)
void rt_hw_secondary_cpu_up(void)
{
    rt_uint64_t entry_pa = (rt_uint64_t)rt_kmem_v2p((void *)_secondary_cpu_entry);

    if (entry_pa == 0ULL || entry_pa == (rt_uint64_t)ARCH_MAP_FAILED)
    {
        entry_pa = (rt_uint64_t)(uintptr_t)_secondary_cpu_entry;
    }

    rt_secondary_cpu_boot_addr = entry_pa;
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH,
                         (void *)&rt_secondary_cpu_boot_addr,
                         (int)sizeof(rt_secondary_cpu_boot_addr));
    __asm__ volatile("dsb sy\nsev" ::: "memory");
}

void rt_hw_secondary_cpu_bsp_start(void)
{
    int i;

    rt_hw_vector_init();

    rt_hw_spin_lock(&_cpus_lock);

    rt_hw_mmu_ktbl_set((unsigned long)rt_kernel_space.page_table);

    for (i = 0; i < 32; i++)
    {
        arm_gic_set_priority(0, i, 0xa0U);
        arm_gic_set_group(0, i, 0U);
    }
    arm_gic_cpu_init(0, platform_get_gic_cpu_base());
    rt_hw_gtimer_local_enable();

    rt_hw_interrupt_umask(RT_SCHEDULE_IPI);
    rt_hw_interrupt_umask(RT_STOP_IPI);
#if defined(RT_USING_DEVICE)
    rt_hw_interrupt_umask(RT_SMP_CALL_IPI);
#endif

    rt_kprintf("\rcall cpu %d on success\n", rt_hw_cpu_id());

    rt_system_scheduler_start();
}

void rt_hw_secondary_cpu_idle_exec(void)
{
    __asm__ volatile("wfe" ::: "memory");
}
#endif /* RT_USING_SMP */

#if defined(RT_USING_CONSOLE) && defined(RT_USING_THREADSAFE_PRINTF) && defined(RT_USING_SMP)
static struct rt_spinlock s_nu_kprintf_lock = RT_SPINLOCK_INIT;
static char s_nu_kprintf_buf[RT_CPUS_NR][RT_CONSOLEBUF_SIZE];
static rt_size_t s_nu_kprintf_len[RT_CPUS_NR];
static rt_uint8_t s_nu_kprintf_mode[RT_CPUS_NR];
static char s_nu_kprintf_isr_buf[256];

#define NU_KPRINTF_MODE_NONE    0U
#define NU_KPRINTF_MODE_ANSI    1U
#define NU_KPRINTF_MODE_PLAIN   2U

static void nu_kprintf_flush_raw(const char *buf, rt_size_t len)
{
    rt_device_t console_dev;
    rt_ubase_t lock_lvl;

    if (len == 0U)
    {
        return;
    }

    console_dev = rt_console_get_device();
    lock_lvl = rt_spin_lock_irqsave(&s_nu_kprintf_lock);
    if (console_dev == RT_NULL)
    {
        rt_hw_console_output(buf);
    }
    else
    {
        rt_device_write(console_dev, 0, buf, len);
    }
    rt_spin_unlock_irqrestore(&s_nu_kprintf_lock, lock_lvl);
}

static rt_uint8_t nu_kprintf_detect_header(const char *buf, rt_size_t len)
{
    if ((len >= 7U) && (buf[0] == '\033') && (buf[1] == '[') &&
        (buf[len - 2U] == ']') && (buf[len - 1U] == ' ') &&
        (strstr(buf, "\033[0m") == RT_NULL))
    {
        return NU_KPRINTF_MODE_ANSI;
    }

    if ((len >= 5U) && (buf[0] == '[') && (buf[2] == '/') &&
        (buf[len - 2U] == ']') && (buf[len - 1U] == ' ') &&
        (strchr(buf, '\n') == RT_NULL))
    {
        return NU_KPRINTF_MODE_PLAIN;
    }

    return NU_KPRINTF_MODE_NONE;
}

int rt_kprintf(const char *fmt, ...)
{
    va_list args;
    rt_size_t length;
    rt_base_t irq_lvl;
    int cpu;

    if (!rt_console_output_get_enabled() || (fmt == RT_NULL))
    {
        return 0;
    }

    va_start(args, fmt);

    if (rt_interrupt_get_nest() != 0)
    {
        rt_ubase_t lock_lvl;
        rt_device_t console_dev = rt_console_get_device();

        lock_lvl = rt_spin_lock_irqsave(&s_nu_kprintf_lock);
        length = (rt_size_t)rt_vsnprintf(s_nu_kprintf_isr_buf,
                                         sizeof(s_nu_kprintf_isr_buf) - 1U,
                                         fmt,
                                         args);
        if (length > (sizeof(s_nu_kprintf_isr_buf) - 1U))
        {
            length = sizeof(s_nu_kprintf_isr_buf) - 1U;
        }
        s_nu_kprintf_isr_buf[length] = '\0';
        if (console_dev == RT_NULL)
        {
            rt_hw_console_output(s_nu_kprintf_isr_buf);
        }
        else
        {
            rt_device_write(console_dev, 0, s_nu_kprintf_isr_buf, length);
        }
        rt_spin_unlock_irqrestore(&s_nu_kprintf_lock, lock_lvl);
        va_end(args);
        return (int)length;
    }

    irq_lvl = rt_hw_local_irq_disable();
    cpu = rt_hw_cpu_id();
    if ((cpu < 0) || (cpu >= RT_CPUS_NR))
    {
        cpu = 0;
    }

    if (s_nu_kprintf_mode[cpu] == NU_KPRINTF_MODE_NONE)
    {
        char *dst = s_nu_kprintf_buf[cpu];
        rt_uint8_t mode;

        length = (rt_size_t)rt_vsnprintf(dst, RT_CONSOLEBUF_SIZE - 1U, fmt, args);
        if (length > (RT_CONSOLEBUF_SIZE - 1U))
        {
            length = RT_CONSOLEBUF_SIZE - 1U;
        }
        dst[length] = '\0';

        mode = (rt_thread_self() != RT_NULL)
               ? nu_kprintf_detect_header(dst, length)
               : NU_KPRINTF_MODE_NONE;

        if ((mode != NU_KPRINTF_MODE_NONE) && (length < (RT_CONSOLEBUF_SIZE - 128U)))
        {
            s_nu_kprintf_len[cpu] = length;
            s_nu_kprintf_mode[cpu] = mode;
            rt_enter_critical();
            rt_hw_local_irq_enable(irq_lvl);
            va_end(args);
            return (int)length;
        }

        nu_kprintf_flush_raw(dst, length);
        rt_hw_local_irq_enable(irq_lvl);
        va_end(args);
        return (int)length;
    }
    else
    {
        rt_size_t cur_len = s_nu_kprintf_len[cpu];
        rt_size_t avail = (RT_CONSOLEBUF_SIZE - 1U) - cur_len;
        char *append_ptr = &s_nu_kprintf_buf[cpu][cur_len];
        rt_bool_t done = RT_FALSE;

        length = (rt_size_t)rt_vsnprintf(append_ptr, avail, fmt, args);
        if (length > avail)
        {
            length = avail;
        }
        cur_len += length;
        s_nu_kprintf_buf[cpu][cur_len] = '\0';
        s_nu_kprintf_len[cpu] = cur_len;

        if (s_nu_kprintf_mode[cpu] == NU_KPRINTF_MODE_ANSI)
        {
            if (strstr(append_ptr, "\033[0m") != RT_NULL)
            {
                done = RT_TRUE;
            }
        }
        else if (strchr(append_ptr, '\n') != RT_NULL)
        {
            done = RT_TRUE;
        }

        if (done || (cur_len >= (RT_CONSOLEBUF_SIZE - 64U)))
        {
            nu_kprintf_flush_raw(s_nu_kprintf_buf[cpu], cur_len);
            s_nu_kprintf_len[cpu] = 0U;
            s_nu_kprintf_mode[cpu] = NU_KPRINTF_MODE_NONE;
            rt_hw_local_irq_enable(irq_lvl);
            rt_exit_critical();
            va_end(args);
            return (int)length;
        }

        rt_hw_local_irq_enable(irq_lvl);
        va_end(args);
        return (int)length;
    }
}
#endif /* RT_USING_CONSOLE && RT_USING_THREADSAFE_PRINTF && RT_USING_SMP */

#endif /* defined(USE_MA35_AARCH64) */
