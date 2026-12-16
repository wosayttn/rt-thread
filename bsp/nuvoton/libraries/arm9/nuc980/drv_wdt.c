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

/* Pick a suitable wdt timeout interval, it is a trade-off between the
   consideration of timeout accuracy and the system performance. The MIN_CYCLES
   parameter is a numerical value of the toutsel setting, and it must be set to
   a correct one which matches to the literal meaning of MIN_TOUTSEL. */
#define MIN_TOUTSEL                 (WDT_TIMEOUT_2POW10)
#define MIN_CYCLES                  (1024ULL)

/* Integer-rounded conversions using 64-bit arithmetic (no soft-FP or 32-bit overflow). */
static inline int nu_wdt_sec_to_it(uint32_t hz, uint32_t secs)
{
    rt_uint64_t it = ((rt_uint64_t)secs * (rt_uint64_t)hz + (MIN_CYCLES / 2ULL)) / MIN_CYCLES;
    return (it == 0ULL) ? 1 : (int)it;
}

static inline uint32_t nu_wdt_it_to_sec(uint32_t hz, int iterations)
{
    if ((hz == 0U) || (iterations <= 0))
    {
        return 0U;
    }
    return (uint32_t)(((rt_uint64_t)(uint32_t)iterations * MIN_CYCLES + ((rt_uint64_t)hz / 2ULL)) / (rt_uint64_t)hz);
}

/* Private typedef --------------------------------------------------------------*/
struct soft_time_handle
{
    int clock_hz;
    int wanted_sec;
    int report_sec;
    int left_iterations;
    int full_iterations;
    rt_bool_t expired;
    rt_bool_t feed_dog;
};

typedef volatile struct soft_time_handle soft_time_handle_t;

/* Private functions ------------------------------------------------------------*/
static rt_err_t wdt_init(rt_watchdog_t *dev);
static rt_err_t wdt_control(rt_watchdog_t *dev, int cmd, void *args);
static uint32_t wdt_get_working_hz(void);
static void soft_time_init(soft_time_handle_t *const soft_time);
static void soft_time_setup(uint32_t wanted_sec, uint32_t hz, soft_time_handle_t *const soft_time);
static void soft_time_feed_dog(soft_time_handle_t *const soft_time);
static void nu_wdt_isr(int vector, void *param);

#if defined(RT_USING_PM)
    static int wdt_pm_suspend(const struct rt_device *device, rt_uint8_t mode);
    static void wdt_pm_resume(const struct rt_device *device, rt_uint8_t mode);
    static int wdt_pm_frequency_change(const struct rt_device *device, rt_uint8_t mode);
    static void soft_time_frequency_change(uint32_t new_hz, soft_time_handle_t *const st);
    static rt_bool_t s_wdt_was_enabled = RT_FALSE;
#endif

/* Public functions -------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
static soft_time_handle_t soft_time;
static struct rt_watchdog_device device_wdt;
static const struct rt_watchdog_ops ops_wdt =
{
    .init = wdt_init,
    .control = wdt_control,
};

#if defined(RT_USING_PM)

static const struct rt_device_pm_ops device_pm_ops =
{
    .suspend = wdt_pm_suspend,
    .resume = wdt_pm_resume,
    .frequency_change = wdt_pm_frequency_change
};
#endif

#if defined(RT_USING_PM)

#define NU_WDT_CTL_W1C_MASK (0x2CUL) /* RSTF(bit2), IF(bit3), WKF(bit5) */

/* device pm suspend() entry. */
static int wdt_pm_suspend(const struct rt_device *device, rt_uint8_t mode)
{
    (void)device;

    switch (mode)
    {
    case PM_SLEEP_MODE_NONE:
    case PM_SLEEP_MODE_IDLE:
    case PM_SLEEP_MODE_STANDBY:
    case PM_SLEEP_MODE_SHUTDOWN:
        break;

    case PM_SLEEP_MODE_LIGHT:
    case PM_SLEEP_MODE_DEEP:
    {
        uint32_t ctl = inpw(REG_WDT_CTL);
        s_wdt_was_enabled = (ctl & (1UL << 7)) ? RT_TRUE : RT_FALSE;
        if (s_wdt_was_enabled)
        {
            outpw(REG_WDT_CTL, (ctl & ~(NU_WDT_CTL_W1C_MASK | (1UL << 7))));
        }
        break;
    }

    default:
        break;
    }

    return (int)RT_EOK;
}

/* device pm resume() entry. */
static void wdt_pm_resume(const struct rt_device *device, rt_uint8_t mode)
{
    (void)device;

    switch (mode)
    {
    case PM_SLEEP_MODE_NONE:
    case PM_SLEEP_MODE_IDLE:
    case PM_SLEEP_MODE_STANDBY:
    case PM_SLEEP_MODE_SHUTDOWN:
        break;

    case PM_SLEEP_MODE_LIGHT:
    case PM_SLEEP_MODE_DEEP:
        if (s_wdt_was_enabled)
        {
            outpw(REG_WDT_CTL, (inpw(REG_WDT_CTL) & ~NU_WDT_CTL_W1C_MASK) | (1UL << 7));
        }
        break;

    default:
        break;
    }
}

/* device pm frequency_change() entry. */
static int wdt_pm_frequency_change(const struct rt_device *device, rt_uint8_t mode)
{
    (void)device;
    (void)mode;

    if (soft_time.clock_hz > 0)
    {
        soft_time_frequency_change(wdt_get_working_hz(), &soft_time);
    }
    return (int)RT_EOK;
}

static void soft_time_frequency_change(uint32_t new_hz, soft_time_handle_t *const st)
{
    rt_base_t level;
    struct soft_time_handle new_time;
    rt_bool_t corner_case = RT_FALSE;

    if ((new_hz == 0U) || (st->clock_hz <= 0))
    {
        return;
    }

    level = rt_hw_interrupt_disable();

    new_time.clock_hz = (int)new_hz;
    new_time.feed_dog = st->feed_dog;
    new_time.expired = st->expired;
    new_time.wanted_sec = st->wanted_sec;
    new_time.full_iterations = nu_wdt_sec_to_it(new_hz, (uint32_t)st->wanted_sec);
    new_time.report_sec = (int)nu_wdt_it_to_sec(new_hz, new_time.full_iterations);

    if (st->left_iterations > 0)
    {
        rt_uint64_t scaled = ((rt_uint64_t)(uint32_t)st->left_iterations * (rt_uint64_t)new_hz +
                              ((rt_uint64_t)(uint32_t)st->clock_hz / 2ULL)) / (rt_uint64_t)(uint32_t)st->clock_hz;
        new_time.left_iterations = (int)scaled;
        if (new_time.left_iterations == 0)
        {
            new_time.left_iterations = 1;
            corner_case = RT_TRUE;
        }
    }
    else
    {
        new_time.left_iterations = 0;
    }

    *st = new_time;
    rt_hw_interrupt_enable(level);

    if (corner_case)
    {
        LOG_W("pm frequency change caused wdt left iterations to clamp to 1.");
    }
}
#endif

static void hw_wdt_init(void)
{
    nu_sys_ipclk_enable(WDTCKEN);

    if (WDT_GET_RESET_FLAG())
    {
        LOG_W("System re-boots from watchdog timer reset.\n");
        WDT_CLEAR_RESET_FLAG();
    }

    rt_hw_interrupt_install(IRQ_WDT, nu_wdt_isr, &device_wdt, "wdt");
    rt_hw_interrupt_umask(IRQ_WDT);
}

/* wdt device driver initialize. */
static int rt_hw_wdt_init(void)
{
    rt_err_t ret;

    hw_wdt_init();

    device_wdt.ops = (struct rt_watchdog_ops *)&ops_wdt;
    ret = rt_hw_watchdog_register(&device_wdt, "wdt", RT_DEVICE_FLAG_RDWR, RT_NULL);

#if defined(RT_USING_PM)
    rt_pm_device_register((struct rt_device *)&device_wdt, &device_pm_ops);
#endif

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
    static uint32_t u32ClkTbl[4] = {12000000, 12000000 / 512, 0, 32768};
    uint32_t u32WDT_S = (inpw(REG_CLK_DIVCTL8) & (0x3 << 8)) >> 8;
    uint32_t clk = 0;

    switch (u32WDT_S)
    {
    case 0: // XIN Hz
    case 1: // XIN/512 Hz
    case 3: // 32.768 Hz
        clk = u32ClkTbl[u32WDT_S];
        break;

    case 2: // PCLK2/4096 Hz
        clk = sysGetClock(SYS_PCLK2) * 1000000 / 4096;
        break;

    default:
        break;
    }

    return clk;
}

static void soft_time_init(soft_time_handle_t *const soft_time)
{
    rt_memset((void *)soft_time, 0, sizeof(struct soft_time_handle));

}

static void soft_time_setup(uint32_t wanted_sec, uint32_t hz, soft_time_handle_t *const st)
{
    rt_base_t level;

    level = rt_hw_interrupt_disable();

    st->expired = RT_FALSE;
    st->feed_dog = RT_FALSE;
    st->wanted_sec = (int)wanted_sec;
    st->full_iterations = nu_wdt_sec_to_it(hz, wanted_sec);
    st->left_iterations = st->full_iterations;
    st->report_sec = (int)nu_wdt_it_to_sec(hz, st->full_iterations);
    st->clock_hz = (int)hz;

    rt_hw_interrupt_enable(level);
}

static void soft_time_feed_dog(soft_time_handle_t *const st)
{
    rt_base_t level = rt_hw_interrupt_disable();
    if (!st->expired)
    {
        st->left_iterations = st->full_iterations;
        st->feed_dog = RT_TRUE;
        WDT_RESET_COUNTER();
    }
    rt_hw_interrupt_enable(level);
}

/* Register rt-thread device.control() entry. */
static rt_err_t wdt_control(rt_watchdog_t *dev, int cmd, void *args)
{
    uint32_t wanted_sec, hz;
    uint32_t *buf;
    rt_err_t ret = RT_EOK;

    if (dev == RT_NULL)
        return -RT_EINVAL;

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
        *buf = (uint32_t)soft_time.report_sec;
        break;

    case RT_DEVICE_CTRL_WDT_SET_TIMEOUT:

        if ((args == RT_NULL) || (hz == 0U))
        {
            ret = -RT_EINVAL;
            break;
        }

        wanted_sec = *((uint32_t *)args);

        if (wanted_sec == 0U)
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
        *buf = nu_wdt_it_to_sec(hz, soft_time.left_iterations);
        break;

    case RT_DEVICE_CTRL_WDT_KEEPALIVE:

        /* Reload watchdog countdown immediately */
        soft_time_feed_dog(&soft_time);
        break;

    case RT_DEVICE_CTRL_WDT_START:

        if ((soft_time.full_iterations <= 0) && (hz > 0U))
        {
            soft_time_setup(10U, hz, &soft_time);
        }
        WDT_RESET_COUNTER();
        WDT_Open(MIN_TOUTSEL, WDT_RESET_DELAY_1026CLK, TRUE, TRUE);
        WDT_EnableInt();
        break;

    case RT_DEVICE_CTRL_WDT_STOP:

        WDT_Close();
        break;

    default:
        ret = -RT_EINVAL;
        break;
    }

    return ret;
}

/* wdt interrupt entry */
static void nu_wdt_isr(int vector, void *param)
{
    (void)vector;
    (void)param;

    /* Clear wdt interrupt flag */
    if (WDT_GET_TIMEOUT_INT_FLAG())
    {
        WDT_CLEAR_TIMEOUT_INT_FLAG();
    }

    /* Clear wdt wakeup flag */
    if (WDT_GET_TIMEOUT_WAKEUP_FLAG())
    {
        WDT_CLEAR_TIMEOUT_WAKEUP_FLAG();
    }

    /* Count down without underflowing past 0 */
    if (soft_time.left_iterations > 0)
    {
        soft_time.left_iterations--;
        WDT_RESET_COUNTER();
    }
    else
    {
        if (soft_time.feed_dog && !soft_time.expired)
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
