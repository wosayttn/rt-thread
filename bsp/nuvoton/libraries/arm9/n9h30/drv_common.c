/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "board.h"
#include "drv_common.h"
#include "drv_sys.h"
#if defined(BSP_USING_UART)
#include "drv_uart.h"
#endif

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.common"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#if defined(RT_USING_CACHE)
#if !defined(BOARD_SDRAM_NCNB_SIZE)
#define BOARD_SDRAM_NCNB_SIZE 0
#endif
static struct mem_desc hw_mem_desc[] = {
#if (BOARD_SDRAM_SIZE > BOARD_SDRAM_NCNB_SIZE)
    { /* Cached DDR memory */
      0x00000000UL,
      (rt_uint32_t)(BOARD_SDRAM_SIZE - BOARD_SDRAM_NCNB_SIZE - 1UL),
      0x00000000UL,
      RW_CB },
#endif
    { /* Non-cacheable memory & peripheral space */
      (rt_uint32_t)(BOARD_SDRAM_SIZE - BOARD_SDRAM_NCNB_SIZE),
      0xFFFFFFFFUL,
      (rt_uint32_t)(BOARD_SDRAM_SIZE - BOARD_SDRAM_NCNB_SIZE),
      RW_NCNB },
};
#else
extern void mmu_disable_dcache(void);
extern void mmu_disable_icache(void);
extern void mmu_disable(void);
extern void mmu_invalidate_tlb(void);
#endif

/**
 * This function will initialize N9H30 board.
 */
rt_weak void rt_hw_board_init(void)
{
    /* initialize base clock */
    nu_clock_base_init();

    /* initialize peripheral pin function */
    nu_pin_init();

#if defined(RT_USING_CACHE)
    /* initialize mmu */
    rt_hw_mmu_init(&hw_mem_desc[0], sizeof(hw_mem_desc) / sizeof(hw_mem_desc[0]));
#if (BOARD_SDRAM_NCNB_SIZE > 0)
#if defined(__ARMCC_VERSION)
    {
        extern int Image$$RW_NCNB$$ZI$$Base;
        extern int Image$$RW_NCNB$$ZI$$Limit;
        rt_memset(&Image$$RW_NCNB$$ZI$$Base,
                  0,
                  (rt_size_t)((char *)&Image$$RW_NCNB$$ZI$$Limit - (char *)&Image$$RW_NCNB$$ZI$$Base));
    }
#elif defined(__GNUC__)
    {
        extern char __noncacheable_start;
        extern char __noncacheable_end;
        rt_memset(&__noncacheable_start,
                  0,
                  (rt_size_t)(&__noncacheable_end - &__noncacheable_start));
    }
#endif
#endif
#else
    /* disable I/D cache */
    mmu_disable_dcache();
    mmu_disable_icache();
    mmu_disable();
    mmu_invalidate_tlb();
#endif

    /* initialize hardware interrupt */
    rt_hw_interrupt_init();

    /* initialize systick */
    rt_hw_systick_init();

#ifdef RT_USING_HEAP
    /* init memory system */
    rt_system_heap_init((void *)BOARD_HEAP_START, (void *)BOARD_HEAP_END);
#endif

#if defined(BSP_USING_UART)
    /* initialize uart */
    rt_hw_uart_init();
#endif

#if defined(RT_USING_CONSOLE) && defined(RT_USING_DEVICE)
    rt_console_set_device(RT_CONSOLE_DEVICE_NAME);
#endif

#ifdef RT_USING_COMPONENTS_INIT
    rt_components_board_init();
#endif
}

#if defined(RT_USING_SPI)
/**
  * Attach the spi device to SPI bus, this function must be used after initialization.
  */
rt_err_t rt_hw_spi_device_attach(const char *bus_name, const char *device_name, rt_base_t pin)
{
    rt_err_t ret;
    struct rt_spi_device *spi_device;
    rt_base_t *cs_pin;

    if ((bus_name == RT_NULL) || (device_name == RT_NULL))
    {
        return -RT_EINVAL;
    }

    spi_device = (struct rt_spi_device *)rt_calloc(1, sizeof(struct rt_spi_device));
    if (spi_device == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    cs_pin = (rt_base_t *)rt_malloc(sizeof(rt_base_t));
    if (cs_pin == RT_NULL)
    {
        rt_free(spi_device);
        return -RT_ENOMEM;
    }

    *cs_pin = pin;
#if defined(RT_USING_PIN)
    if (pin != PIN_NONE)
    {
        rt_pin_mode(pin, PIN_MODE_OUTPUT);
        rt_pin_write(pin, PIN_HIGH);
    }
#endif

    ret = rt_spi_bus_attach_device(spi_device, device_name, bus_name, (void *)cs_pin);
    if (ret != RT_EOK)
    {
        rt_free(cs_pin);
        rt_free(spi_device);
    }

    return ret;
}
#endif

rt_weak void rt_hw_cpu_dcache_ops(int ops, void *addr, int size)
{
#if defined(RT_USING_CACHE)
    if ((addr == RT_NULL) || (size <= 0))
    {
        return;
    }

    if ((ops & (RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE)) == (RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE))
    {
        mmu_clean_invalidated_dcache((rt_uint32_t)addr, (rt_uint32_t)size);
    }
    else if (ops & RT_HW_CACHE_FLUSH)
    {
        mmu_clean_dcache((rt_uint32_t)addr, (rt_uint32_t)size);
    }
    else if (ops & RT_HW_CACHE_INVALIDATE)
    {
        mmu_invalidate_dcache((rt_uint32_t)addr, (rt_uint32_t)size);
    }

    if (ops & RT_HW_CACHE_FLUSH)
    {
        /* Drain ARM926EJ-S write buffer so DMA sees cleaned cache lines in RAM. */
#if defined(__CC_ARM)
        register rt_uint32_t zero = 0;
        __asm volatile { mcr p15, 0, zero, c7, c10, 4 }
#elif defined(__GNUC__)
        rt_uint32_t zero = 0;
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" : : "r"(zero) : "memory");
#endif
    }
#else
    RT_UNUSED(ops);
    RT_UNUSED(addr);
    RT_UNUSED(size);
#endif
}
