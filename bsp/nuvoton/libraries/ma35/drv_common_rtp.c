/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(USE_MA35_RTP)

#include "NuMicro.h"
#include "drv_common.h"
#include "board.h"
#include "drv_uart.h"

#include <rthw.h>
#include <rtthread.h>
#include <stdio.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                 "drv.common"
#define DBG_TAG                 LOG_TAG
#include "drv_log.h"

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/
#if defined(RT_USING_IDLE_HOOK)
static void idle_wfi(void);
#endif
extern void nu_clock_init(void);

/* Static Variables ----------------------------------------------------------*/

/* Functions Implementation --------------------------------------------------*/
void SysTick_Handler(void)
{
    rt_interrupt_enter();
    rt_tick_increase();
    rt_interrupt_leave();
}

int rt_hw_systick_init(void)
{
    SystemCoreClockUpdate();
    SysTick_Config(SystemCoreClock / RT_TICK_PER_SECOND);
    return 0;
}

void rt_hw_us_delay(rt_uint32_t us)
{
    rt_uint32_t ticks;
    rt_uint32_t told, tnow, tcnt = 0;
    rt_uint32_t reload = SysTick->LOAD;

    ticks = us * reload / (1000000U / RT_TICK_PER_SECOND);
    told = SysTick->VAL;
    while (1)
    {
        tnow = SysTick->VAL;
        if (tnow != told)
        {
            if (tnow < told)
            {
                tcnt += told - tnow;
            }
            else
            {
                tcnt += reload - tnow + told;
            }
            told = tnow;
            if (tcnt >= ticks)
            {
                break;
            }
        }
    }
}

#if defined(RT_USING_IDLE_HOOK)
static void idle_wfi(void)
{
    __WFI();
}
#endif

rt_weak void nutool_pincfg_init(void)
{
}

rt_weak void rt_hw_board_init(void)
{
    nu_clock_init();

    nutool_pincfg_init();

    rt_hw_interrupt_init();

#if defined(RT_USING_HEAP)
    rt_system_heap_init((void *)BOARD_HEAP_START, (void *)BOARD_HEAP_END);
#endif

#if defined(BSP_USING_UART)
    rt_hw_uart_init();
#endif

#if defined(RT_USING_CONSOLE)
    rt_console_set_device(RT_CONSOLE_DEVICE_NAME);
#endif

#if defined(RT_USING_HEAP)
    rt_kprintf("Heap: Begin@0x%p, END@0x%p, SIZE: %u KiB\n",
               BOARD_HEAP_START,
               BOARD_HEAP_END,
               (unsigned int)(((rt_ubase_t)BOARD_HEAP_END - (rt_ubase_t)BOARD_HEAP_START) / 1024U));
#endif

    rt_hw_systick_init();
#if defined(RT_USING_IDLE_HOOK)
    rt_thread_idle_sethook(idle_wfi);
#endif

#if defined(RT_USING_COMPONENTS_INIT)
    rt_components_board_init();
#endif
}

#endif /* defined(USE_MA35_RTP) */
