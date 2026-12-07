/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "board.h"
#include "drv_sys.h"
#include "drv_uart.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.common"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

#if defined(RT_USING_CACHE)
#if !defined(BOARD_SDRAM_NCNB_SIZE)
    #define BOARD_SDRAM_NCNB_SIZE   0
#endif
static struct mem_desc hw_mem_desc[] =
{
    {
        /* BOARD_SDRAM_SIZE cached DDR memory */
        0x00000000,
        BOARD_SDRAM_SIZE - BOARD_SDRAM_NCNB_SIZE - 1,
        0x00000000,
        RW_CB
    },
    {
        /* Non-cacheable memory */
        BOARD_SDRAM_SIZE - BOARD_SDRAM_NCNB_SIZE,
        0xFFFFFFFF - (BOARD_SDRAM_SIZE - BOARD_SDRAM_NCNB_SIZE) + 1,
        BOARD_SDRAM_SIZE - BOARD_SDRAM_NCNB_SIZE,
        RW_NCNB
    },
};
#endif

/**
 * This function will initial M487 board.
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

    /* initialize uart */
    rt_hw_uart_init();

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
    RT_ASSERT(bus_name != RT_NULL);
    RT_ASSERT(device_name != RT_NULL);

    rt_err_t ret = RT_EOK;
    struct rt_spi_device *spi_device = (struct rt_spi_device *)rt_malloc(sizeof(struct rt_spi_device));
    RT_ASSERT(spi_device != RT_NULL);

    rt_uint32_t *cs_pin = (rt_uint32_t *)rt_malloc(sizeof(rt_uint32_t));
    RT_ASSERT(cs_pin != RT_NULL);

    *cs_pin = pin;
    rt_pin_mode(pin, PIN_MODE_OUTPUT);
    rt_pin_write(pin, PIN_HIGH);

    ret = rt_spi_bus_attach_device(spi_device, device_name, bus_name, (void *)cs_pin);
    RT_ASSERT(ret == RT_EOK);

    return ret;
}
#endif

rt_weak void rt_hw_cpu_dcache_ops(int ops, void *addr, int size)
{
#if defined(RT_USING_CACHE)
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
#else
    RT_UNUSED(ops);
    RT_UNUSED(addr);
    RT_UNUSED(size);
#endif
}
