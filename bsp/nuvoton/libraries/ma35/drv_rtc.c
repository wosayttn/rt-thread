/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Includes ------------------------------------------------------------------*/
#include "rtconfig.h"

#if defined(BSP_USING_RTC)

#include "NuMicro.h"
#include "drv_common.h"
#include "drv_sys.h"
#include <rtdevice.h>
#include <stdlib.h>
#include <sys/time.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG                         "drv.rtc"
#define DBG_TAG                         LOG_TAG
#include "drv_log.h"

/* Convert the real year and month value to the format of struct tm. */
#define CONV_TO_TM_YEAR(year)           ((year) - 1900)
#define CONV_TO_TM_MON(mon)             ((mon) - 1)

/* Convert the tm_year and tm_mon from struct tm to the real value. */
#define CONV_FROM_TM_YEAR(tm_year)      ((tm_year) + 1900)
#define CONV_FROM_TM_MON(tm_mon)        ((tm_mon) + 1)

#define RTC_TM_UPPER_BOUND_2099         \
    {                                   \
        .tm_year = CONV_TO_TM_YEAR(2099), \
        .tm_mon  = CONV_TO_TM_MON(12),  \
        .tm_mday = 31,                  \
        .tm_hour = 23,                  \
        .tm_min  = 59,                  \
        .tm_sec  = 59,                  \
    }

#define RTC_TM_UPPER_BOUND_2038         \
    {                                   \
        .tm_year = CONV_TO_TM_YEAR(2038), \
        .tm_mon  = CONV_TO_TM_MON(1),   \
        .tm_mday = 19,                  \
        .tm_hour = 3,                   \
        .tm_min  = 14,                  \
        .tm_sec  = 7,                   \
    }

#define RTC_TM_LOWER_BOUND              \
    {                                   \
        .tm_year = CONV_TO_TM_YEAR(2000), \
        .tm_mon  = CONV_TO_TM_MON(1),   \
        .tm_mday = 1,                   \
        .tm_hour = 0,                   \
        .tm_min  = 0,                   \
        .tm_sec  = 0,                   \
    }

/* Types / Structures ---------------------------------------------------------*/

/* Static Function Prototypes ------------------------------------------------*/
static rt_err_t nu_rtc_init(void);
static rt_err_t nu_rtc_get_secs(time_t *sec);
static rt_err_t nu_rtc_set_secs(time_t *sec);
static rt_err_t nu_rtc_get_alarm(struct rt_rtc_wkalarm *alarm);
static rt_err_t nu_rtc_set_alarm(struct rt_rtc_wkalarm *alarm);
static rt_err_t nu_rtc_is_date_valid(const time_t t);
#if defined(RT_USING_ALARM)
static void nu_rtc_alarm_reset(void);
static void nu_rtc_isr(int vector, void *param);
#endif

/* Static Variables ----------------------------------------------------------*/
static const struct rt_rtc_ops nu_rtc_ops =
{
    .init        = nu_rtc_init,
    .get_secs    = nu_rtc_get_secs,
    .set_secs    = nu_rtc_set_secs,
    .get_alarm   = nu_rtc_get_alarm,
    .set_alarm   = nu_rtc_set_alarm,
    .get_timeval = RT_NULL,
    .set_timeval = RT_NULL,
};

static rt_rtc_dev_t device_rtc;
static rt_bool_t s_rtc_soft_fallback = RT_FALSE;
static time_t s_soft_base_sec = 0;
static rt_tick_t s_soft_base_tick = 0;
#if defined(RT_USING_ALARM)
static rt_bool_t s_alarm_enabled = RT_FALSE;
static struct rt_rtc_wkalarm s_soft_alarm;
static struct rt_timer s_soft_alarm_timer;
static rt_bool_t s_soft_timer_inited = RT_FALSE;
#endif

/* Functions Implementation --------------------------------------------------*/
static time_t nu_rtc_default_epoch(void)
{
    struct tm tm_def;

    rt_memset(&tm_def, 0, sizeof(tm_def));
    tm_def.tm_year = CONV_TO_TM_YEAR(2026);
    tm_def.tm_mon  = CONV_TO_TM_MON(1);
    tm_def.tm_mday = 1;
    return timegm(&tm_def);
}

static time_t nu_rtc_soft_now(void)
{
    rt_tick_t delta_ticks = rt_tick_get() - s_soft_base_tick;

    return s_soft_base_sec + (time_t)(delta_ticks / RT_TICK_PER_SECOND);
}

#if defined(RT_USING_ALARM)
static void nu_rtc_soft_alarm_timeout(void *parameter)
{
    RT_UNUSED(parameter);

    if (s_alarm_enabled)
    {
        rt_alarm_update(&device_rtc.parent, 1);
    }
}

static void nu_rtc_soft_alarm_schedule(void)
{
    time_t now_sec;
    struct tm tm_now;
    rt_int32_t now_day_sec, alm_day_sec, diff_sec;
    rt_tick_t timeout_ticks;

    if (!s_soft_timer_inited)
    {
        return;
    }

    rt_timer_stop(&s_soft_alarm_timer);
    if (!s_alarm_enabled)
    {
        return;
    }

    now_sec = nu_rtc_soft_now();
    rt_memset(&tm_now, 0, sizeof(tm_now));
    gmtime_r(&now_sec, &tm_now);

    now_day_sec = tm_now.tm_hour * 3600 + tm_now.tm_min * 60 + tm_now.tm_sec;
    alm_day_sec = s_soft_alarm.tm_hour * 3600 + s_soft_alarm.tm_min * 60 + s_soft_alarm.tm_sec;
    diff_sec = alm_day_sec - now_day_sec;
    if (diff_sec <= 0)
    {
        diff_sec += 86400;
    }

    timeout_ticks = (rt_tick_t)diff_sec * RT_TICK_PER_SECOND;
    rt_timer_control(&s_soft_alarm_timer, RT_TIMER_CTRL_SET_TIME, &timeout_ticks);
    rt_timer_start(&s_soft_alarm_timer);
}
#endif

static rt_err_t nu_rtc_enable_soft_fallback(void)
{
    s_rtc_soft_fallback = RT_TRUE;
    s_soft_base_sec = nu_rtc_default_epoch();
    s_soft_base_tick = rt_tick_get();
#if defined(RT_USING_ALARM)
    if (!s_soft_timer_inited)
    {
        rt_timer_init(&s_soft_alarm_timer, "rtc_alm",
                      nu_rtc_soft_alarm_timeout, RT_NULL,
                      RT_TICK_PER_SECOND,
                      RT_TIMER_FLAG_ONE_SHOT | RT_TIMER_FLAG_SOFT_TIMER);
        s_soft_timer_inited = RT_TRUE;
    }
#endif
    LOG_I("HW RTC isolated (VBAT/TZNS); using tick-backed RTC fallback.");
    return RT_EOK;
}

static rt_err_t nu_rtc_init(void)
{
    CLK_EnableModuleClock(RTC_MODULE);
#if !defined(USE_MA35_RTP)
    {
        rt_uint32_t wait_us = 0U;

        while ((RTC->PWRCTL & RTC_PWRCTL_ISORLS_Msk) == 0U)
        {
            if (wait_us >= 10000U)
            {
                return nu_rtc_enable_soft_fallback();
            }
            rt_hw_us_delay(500);
            wait_us += 500U;
        }
    }

    if ((CLK->STATUS & CLK_STATUS_LXTSTB_Msk) == 0U)
    {
        RTC_SetClockSource(RTC_CLOCK_SOURCE_LIRC32K);
        rt_hw_us_delay(200);
    }
#endif
    if (RTC_Open(RT_NULL) < 0)
    {
#if !defined(USE_MA35_RTP)
        RTC_SetClockSource(RTC_CLOCK_SOURCE_LIRC32K);
        rt_hw_us_delay(200);
        if (RTC_Open(RT_NULL) < 0)
#endif
        {
            return nu_rtc_enable_soft_fallback();
        }
    }

    s_rtc_soft_fallback = RT_FALSE;
    RTC_DisableInt(RTC_INTEN_ALMIEN_Msk | RTC_INTEN_TICKIEN_Msk |
                   RTC_INTEN_TAMP0IEN_Msk | RTC_INTEN_TAMP1IEN_Msk);

#if defined(RT_USING_ALARM)
    nu_rtc_alarm_reset();
    RTC_EnableInt(RTC_INTEN_ALMIEN_Msk);

    rt_hw_interrupt_install(RTC_IRQn, nu_rtc_isr, &device_rtc, "rtc");
    rt_hw_interrupt_umask(RTC_IRQn);
#endif

    return RT_EOK;
}

#if defined(RT_USING_ALARM)
static void nu_rtc_alarm_reset(void)
{
    S_RTC_TIME_DATA_T alarm;

    rt_memset(&alarm, 0, sizeof(alarm));
    alarm.u32Year      = RTC_YEAR2000;
    alarm.u32Month     = 0;
    alarm.u32Day       = 0;
    alarm.u32Hour      = 0;
    alarm.u32Minute    = 0;
    alarm.u32Second    = 0;
    alarm.u32TimeScale = RTC_CLOCK_24;

    RTC_SetAlarmDateAndTime(&alarm);

    RTC_SetAlarmDateMask(0, 0, 0, 0, 0, 0);
    RTC_SetAlarmTimeMask(0, 0, 0, 0, 0, 0);

    RTC_CLEAR_ALARM_INT_FLAG();
}
#endif

static rt_err_t nu_rtc_is_date_valid(const time_t t)
{
    static struct tm tm_upper_2099 = RTC_TM_UPPER_BOUND_2099;
    static struct tm tm_upper_2038 = RTC_TM_UPPER_BOUND_2038;
    static struct tm tm_lower = RTC_TM_LOWER_BOUND;
    static time_t t_upper, t_lower;
    static rt_bool_t initialised = RT_FALSE;

    if (!initialised)
    {
        t_upper = (sizeof(time_t) > 4U) ? timegm(&tm_upper_2099) : timegm(&tm_upper_2038);
        t_lower = timegm(&tm_lower);
        initialised = RT_TRUE;
    }

    if ((t > t_upper) || (t < t_lower))
        return -RT_EINVAL;

    return RT_EOK;
}

static rt_err_t nu_rtc_get_secs(time_t *sec)
{
    struct tm tm_out;
    S_RTC_TIME_DATA_T hw_time;

    if (sec == RT_NULL)
        return -RT_EINVAL;

    if (s_rtc_soft_fallback)
    {
        *sec = nu_rtc_soft_now();
        return RT_EOK;
    }

    rt_memset(&hw_time, 0, sizeof(hw_time));
    RTC_GetDateAndTime(&hw_time);

    rt_memset(&tm_out, 0, sizeof(tm_out));
    tm_out.tm_year = CONV_TO_TM_YEAR(hw_time.u32Year);
    tm_out.tm_mon  = CONV_TO_TM_MON(hw_time.u32Month);
    tm_out.tm_mday = hw_time.u32Day;
    tm_out.tm_hour = hw_time.u32Hour;
    tm_out.tm_min  = hw_time.u32Minute;
    tm_out.tm_sec  = hw_time.u32Second;
    *sec = timegm(&tm_out);

    return RT_EOK;
}

static rt_err_t nu_rtc_set_secs(time_t *sec)
{
    struct tm tm_in;
    S_RTC_TIME_DATA_T hw_time;
    rt_err_t err;

    if (sec == RT_NULL)
        return -RT_EINVAL;

    err = nu_rtc_is_date_valid(*sec);
    if (err != RT_EOK)
        return err;

    if (s_rtc_soft_fallback)
    {
        s_soft_base_sec = *sec;
        s_soft_base_tick = rt_tick_get();
#if defined(RT_USING_ALARM)
        nu_rtc_soft_alarm_schedule();
#endif
        return RT_EOK;
    }

    rt_memset(&tm_in, 0, sizeof(tm_in));
    rt_memset(&hw_time, 0, sizeof(hw_time));
    gmtime_r(sec, &tm_in);
    hw_time.u32Year      = CONV_FROM_TM_YEAR(tm_in.tm_year);
    hw_time.u32Month     = CONV_FROM_TM_MON(tm_in.tm_mon);
    hw_time.u32Day       = tm_in.tm_mday;
    hw_time.u32DayOfWeek = (uint32_t)tm_in.tm_wday;
    hw_time.u32Hour      = tm_in.tm_hour;
    hw_time.u32Minute    = tm_in.tm_min;
    hw_time.u32Second    = tm_in.tm_sec;
    hw_time.u32TimeScale = RTC_CLOCK_24;
    hw_time.u32AmPm      = 0;

    RTC_SetDateAndTime(&hw_time);

    return RT_EOK;
}

static rt_err_t nu_rtc_get_alarm(struct rt_rtc_wkalarm *alarm)
{
#if defined(RT_USING_ALARM)
    S_RTC_TIME_DATA_T hw_alarm;

    if (alarm == RT_NULL)
        return -RT_EINVAL;

    if (s_rtc_soft_fallback)
    {
        *alarm = s_soft_alarm;
        alarm->enable = s_alarm_enabled;
        return RT_EOK;
    }

    rt_memset(&hw_alarm, 0, sizeof(hw_alarm));
    RTC_GetAlarmDateAndTime(&hw_alarm);

    alarm->enable  = s_alarm_enabled;
    alarm->tm_hour = hw_alarm.u32Hour;
    alarm->tm_min  = hw_alarm.u32Minute;
    alarm->tm_sec  = hw_alarm.u32Second;

    return RT_EOK;
#else
    RT_UNUSED(alarm);
    return -RT_ENOSYS;
#endif
}

static rt_err_t nu_rtc_set_alarm(struct rt_rtc_wkalarm *alarm)
{
#if defined(RT_USING_ALARM)
    S_RTC_TIME_DATA_T hw_alarm;

    if (alarm == RT_NULL)
        return -RT_EINVAL;

    if (s_rtc_soft_fallback)
    {
        s_soft_alarm = *alarm;
        s_alarm_enabled = alarm->enable ? RT_TRUE : RT_FALSE;
        nu_rtc_soft_alarm_schedule();
        return RT_EOK;
    }

    if (alarm->enable)
    {
        rt_memset(&hw_alarm, 0, sizeof(hw_alarm));
        hw_alarm.u32Year      = RTC_YEAR2000;
        hw_alarm.u32Month     = 0;
        hw_alarm.u32Day       = 0;
        hw_alarm.u32Hour      = alarm->tm_hour;
        hw_alarm.u32Minute    = alarm->tm_min;
        hw_alarm.u32Second    = alarm->tm_sec;
        hw_alarm.u32TimeScale = RTC_CLOCK_24;

        RTC_SetAlarmDateMask(1, 1, 1, 1, 1, 1);
        RTC_SetAlarmDateAndTime(&hw_alarm);
        RTC_CLEAR_ALARM_INT_FLAG();
        RTC_EnableInt(RTC_INTEN_ALMIEN_Msk);
        s_alarm_enabled = RT_TRUE;
    }
    else
    {
        RTC_DisableInt(RTC_INTEN_ALMIEN_Msk);
        nu_rtc_alarm_reset();
        s_alarm_enabled = RT_FALSE;
    }

    return RT_EOK;
#else
    RT_UNUSED(alarm);
    return -RT_ENOSYS;
#endif
}

int rt_hw_rtc_init(void)
{
    rt_err_t ret;

    device_rtc.ops = &nu_rtc_ops;
    ret = rt_hw_rtc_register(&device_rtc, "rtc", RT_DEVICE_FLAG_RDWR, RT_NULL);
    if (ret == RT_EOK)
    {
        ret = rt_device_init(&device_rtc.parent);
    }

    return (int)ret;
}
INIT_BOARD_EXPORT(rt_hw_rtc_init);

#if defined(RT_USING_ALARM)
static void nu_rtc_isr(int vector, void *param)
{
    RT_UNUSED(vector);
    RT_UNUSED(param);

    if (RTC_GET_TICK_INT_FLAG())
    {
        RTC_CLEAR_TICK_INT_FLAG();
    }

    if (RTC_GET_ALARM_INT_FLAG())
    {
        RTC_CLEAR_ALARM_INT_FLAG();
        rt_alarm_update(&device_rtc.parent, 0);
    }
}
#endif

/* Other Implementations (e.g., MSH commands) --------------------------------*/
#if defined(NU_RTC_SUPPORT_MSH_CMD)
static rt_err_t msh_rtc_set_date(int argc, char **argv)
{
    rt_uint32_t index, len, arg[3];

    rt_memset(arg, 0, sizeof(arg));
    len = (argc >= 4) ? 4 : argc;

    for (index = 0; index < (len - 1); index++)
    {
        arg[index] = atol(argv[index + 1]);
    }

    return set_date(arg[0], arg[1], arg[2]);
}
MSH_CMD_EXPORT_ALIAS(msh_rtc_set_date, nu_rtc_set_date, e.g: nu_rtc_set_date 2026 1 20);

static rt_err_t msh_rtc_set_time(int argc, char **argv)
{
    rt_uint32_t index, len, arg[3];

    rt_memset(arg, 0, sizeof(arg));
    len = (argc >= 4) ? 4 : argc;

    for (index = 0; index < (len - 1); index++)
    {
        arg[index] = atol(argv[index + 1]);
    }

    return set_time(arg[0], arg[1], arg[2]);
}
MSH_CMD_EXPORT_ALIAS(msh_rtc_set_time, nu_rtc_set_time, e.g: nu_rtc_set_time 18 30 00);
#endif

#endif /* defined(BSP_USING_RTC) */

