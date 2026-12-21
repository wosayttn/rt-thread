/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.wdt"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/*
 * Pick a suitable hardware WDT timeout interval based on clock source so the
 * ISR rate stays reasonable even when clocked from 12 MHz XIN.
 */
static uint32_t wdt_pick_toutsel(uint32_t hz, uint32_t *cycles_out)
{
    if (hz >= 1000000U)
    {
        *cycles_out = 262144U;
        return WDT_TIMEOUT_2POW18;
    }
    *cycles_out = 1024U;
    return WDT_TIMEOUT_2POW10;
}

static uint32_t conv_sec_to_it(uint32_t hz, uint32_t secs, uint32_t cycles)
{
    if (hz == 0U || cycles == 0U)
    {
        return 0U;
    }
    return (uint32_t)((((rt_uint64_t)secs * (rt_uint64_t)hz) + (cycles / 2U)) / cycles);
}

static uint32_t conv_it_to_sec(uint32_t hz, uint32_t iterations, uint32_t cycles)
{
    if (hz == 0U)
    {
        return 0U;
    }
    return (uint32_t)((((rt_uint64_t)iterations * (rt_uint64_t)cycles) + (hz / 2U)) / hz);
}

/* Private typedef --------------------------------------------------------------*/
struct soft_time_handle
{
    uint32_t clock_hz;
    uint32_t toutsel;
    uint32_t cycles;
    uint32_t wanted_sec;
    uint32_t report_sec;
    uint32_t left_iterations;
    uint32_t full_iterations;
    rt_bool_t expired;
    rt_bool_t feed_dog;
};

typedef volatile struct soft_time_handle soft_time_handle_t;

/* Private functions ------------------------------------------------------------*/
static rt_err_t wdt_init(rt_watchdog_t *dev);
static rt_err_t wdt_control(rt_watchdog_t *dev, int cmd, void *args);
static uint32_t wdt_get_working_hz(void);
static void soft_time_init(soft_time_handle_t * const soft_time);
static void soft_time_setup(uint32_t wanted_sec, uint32_t hz, soft_time_handle_t * const soft_time);
static void soft_time_feed_dog(soft_time_handle_t * const soft_time);
static void nu_wdt_isr(int vector, void *param);

/* Public functions -------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
static soft_time_handle_t soft_time;
static struct rt_watchdog_device device_wdt;
static const struct rt_watchdog_ops ops_wdt = {
    .init = wdt_init,
    .control = wdt_control,
};

static void hw_wdt_init(void)
{
    nu_sys_ipclk_enable(WDTCKEN);

    rt_hw_interrupt_install(IRQ_WDT, nu_wdt_isr, &device_wdt, "wdt");
    rt_hw_interrupt_umask(IRQ_WDT);
}

/* wdt device driver initialize. */
static int rt_hw_wdt_init(void)
{
    rt_err_t ret;

    hw_wdt_init();

    device_wdt.ops = &ops_wdt;
    ret = rt_hw_watchdog_register(&device_wdt, "wdt", RT_DEVICE_FLAG_RDWR, RT_NULL);

    return (int)ret;
}
INIT_BOARD_EXPORT(rt_hw_wdt_init);

/* Register rt-thread device.init() entry. */
static rt_err_t wdt_init(rt_watchdog_t *dev)
{
    soft_time_init(&soft_time);

    return RT_EOK;
}

static uint32_t wdt_get_working_hz(void)
{
    static uint32_t u32ClkTbl[4] = { 12000000, 12000000 / 128, 0, 32768 };
    uint32_t u32WDT_S = (inpw(REG_CLK_DIVCTL8) & (0x3 << 8)) >> 8;
    uint32_t clk = 0;

    switch (u32WDT_S)
    {
    case 0: // XIN Hz
    case 1: // XIN/128 Hz
    case 3: // 32.768 Hz
        clk = u32ClkTbl[u32WDT_S];
        break;

    case 2: // PCLK/4096 Hz
        clk = sysGetClock(SYS_PCLK) * 1000000 / 4096;
        break;

    default:
        break;
    }

    return clk;
}

static void soft_time_init(soft_time_handle_t * const soft_time)
{
    rt_memset((void *)soft_time, 0, sizeof(struct soft_time_handle));
}

static void soft_time_setup(uint32_t wanted_sec, uint32_t hz, soft_time_handle_t * const soft_time)
{
    uint32_t cycles = 1024U;
    uint32_t toutsel = wdt_pick_toutsel(hz, &cycles);
    uint32_t full_it = conv_sec_to_it(hz, wanted_sec, cycles);
    rt_base_t level;

    if (full_it == 0U)
    {
        full_it = 1U;
    }

    level = rt_hw_interrupt_disable();
    soft_time->expired = RT_FALSE;
    soft_time->feed_dog = RT_FALSE;
    soft_time->toutsel = toutsel;
    soft_time->cycles = cycles;
    soft_time->wanted_sec = wanted_sec;
    soft_time->full_iterations = full_it;
    soft_time->left_iterations = full_it;
    soft_time->report_sec = conv_it_to_sec(hz, full_it, cycles);
    soft_time->clock_hz = hz;
    rt_hw_interrupt_enable(level);
}

static void soft_time_feed_dog(soft_time_handle_t * const soft_time)
{
    rt_base_t level = rt_hw_interrupt_disable();
    if (!soft_time->expired)
    {
        soft_time->feed_dog = RT_TRUE;
        soft_time->left_iterations = soft_time->full_iterations;
    }
    rt_hw_interrupt_enable(level);
}

/* Register rt-thread device.control() entry. */
static rt_err_t wdt_control(rt_watchdog_t *dev, int cmd, void *args)
{
    uint32_t wanted_sec, hz;
    uint32_t *buf;
    rt_err_t ret = RT_EOK;

    if (dev == NULL)
    {
        return -RT_EINVAL;
    }

    hz = wdt_get_working_hz();

    switch (cmd)
    {
    case RT_DEVICE_CTRL_WDT_GET_TIMEOUT:

        if (args == RT_NULL)
        {
            ret = -RT_EINVAL;
            break;
        }

        buf = (uint32_t *)args;
        *buf = soft_time.report_sec;
        break;

    case RT_DEVICE_CTRL_WDT_SET_TIMEOUT:

        if (args == RT_NULL || hz == 0U)
        {
            ret = -RT_EINVAL;
            break;
        }

        wanted_sec = *((uint32_t *)args);

        if (wanted_sec == 0)
        {
            ret = -RT_EINVAL;
            break;
        }

        soft_time_setup(wanted_sec, hz, &soft_time);
        break;

    case RT_DEVICE_CTRL_WDT_GET_TIMELEFT:

        if (args == RT_NULL)
        {
            ret = -RT_EINVAL;
            break;
        }

        buf = (uint32_t *)args;
        *buf = conv_it_to_sec(hz, soft_time.left_iterations, soft_time.cycles);
        break;

    case RT_DEVICE_CTRL_WDT_KEEPALIVE:

        /* Reload soft watchdog countdown. */
        soft_time_feed_dog(&soft_time);
        break;

    case RT_DEVICE_CTRL_WDT_START:

        if (soft_time.full_iterations == 0U)
        {
            ret = -RT_EINVAL;
            break;
        }

        WDT_RESET_COUNTER();
        WDT_Open(soft_time.toutsel, WDT_RESET_DELAY_1026CLK, TRUE, TRUE);
        WDT_EnableInt();
        break;

    case RT_DEVICE_CTRL_WDT_STOP:

        WDT_Close();
        break;

    default:
        ret = -RT_EINVAL;
    }

    return ret;
}

/* wdt interrupt entry */
static void nu_wdt_isr(int vector, void *param)
{
    /* Clear wdt interrupt flag */
    if (WDT_GET_TIMEOUT_INT_FLAG())
    {
        WDT_CLEAR_TIMEOUT_INT_FLAG();
    }

    /* The soft time has not reached the configured timeout yet. Clear the wdt counter
       anyway to prevent the system from hardware wdt reset. */
    if (soft_time.left_iterations > 0U)
    {
        soft_time.left_iterations--;
        WDT_RESET_COUNTER();
    }
    /* The soft time reached the configured timeout boundary. Clear the wdt
       counter if the application has fed the dog at least once until now. */
    else
    {
        if ((soft_time.feed_dog) && (!soft_time.expired))
        {
            WDT_RESET_COUNTER();
            soft_time.feed_dog = RT_FALSE;
            soft_time.left_iterations = soft_time.full_iterations;
        }
        else
        {
            /* Application did not feed the dog in time. */
            soft_time.expired = RT_TRUE;
        }
    }
}
