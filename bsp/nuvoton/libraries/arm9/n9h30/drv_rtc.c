/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "drv_sys.h"
#include <sys/time.h>

/* Defines / Macros ----------------------------------------------------------*/
#undef LOG_TAG
#define LOG_TAG "drv.rtc"
#define DBG_TAG LOG_TAG
#include "drv_log.h"

/* convert the real year and month value to the format of struct tm. */
#define CONV_TO_TM_YEAR(year)           ((year) - 1900)
#define CONV_TO_TM_MON(mon)             ((mon) - 1)

/* convert the tm_year and tm_mon from struct tm to the real value. */
#define CONV_FROM_TM_YEAR(tm_year)      ((tm_year) + 1900)
#define CONV_FROM_TM_MON(tm_mon)        ((tm_mon) + 1)

/* rtc date upper bound reaches the year of 2038 (32-bit time_t). */
#define RTC_TM_UPPER_BOUND                                              \
{   .tm_year = CONV_TO_TM_YEAR(2038),                                   \
    .tm_mon  = CONV_TO_TM_MON(1),                                       \
    .tm_mday  = 19,                                                     \
    .tm_hour  = 3,                                                      \
    .tm_min = 14,                                                       \
    .tm_sec  = 07,                                                      \
}

/* rtc date lower bound reaches the year of 2000. */
#define RTC_TM_LOWER_BOUND                                              \
{   .tm_year = CONV_TO_TM_YEAR(2000),                                   \
    .tm_mon  = CONV_TO_TM_MON(1),                                       \
    .tm_mday  = 1,                                                      \
    .tm_hour  = 0,                                                      \
    .tm_min = 0,                                                        \
    .tm_sec  = 0,                                                       \
}

/* Private typedef --------------------------------------------------------------*/

/* Private functions ------------------------------------------------------------*/
static rt_err_t nu_rtc_control(rt_device_t dev, int cmd, void *args);

static rt_err_t nu_rtc_is_date_valid(const time_t t);
static rt_err_t nu_rtc_init(void);

#if defined(RT_USING_ALARM)
    static void nu_rtc_alarm_reset(void);
    static void nu_rtc_isr(int vector, void *param);
#endif

/* Public functions -------------------------------------------------------------*/

/* Private variables ------------------------------------------------------------*/
static struct rt_device device_rtc;
static struct rt_mutex s_rtc_lock;

#ifdef RT_USING_DEVICE_OPS
static const struct rt_device_ops nu_rtc_ops =
{
    .control = nu_rtc_control,
};
#endif

static rt_err_t nu_rtc_init(void)
{
    S_RTC_TIME_DATA_T sInitTime = {0};
    rt_bool_t rtc_active;

    nu_sys_ipclk_enable(RTCCKEN);

    rtc_active = (inp32(REG_RTC_INIT) & 0x01U) ? RT_TRUE : RT_FALSE;

    /* Preserve battery-backed RTC time if already active. */
    if (!rtc_active)
    {
        /* Default time setting */
        sInitTime.u32Year = 2015;
        sInitTime.u32cMonth = 5;
        sInitTime.u32cDay = 25;
        sInitTime.u32cHour = 13;
        sInitTime.u32cMinute = 30;
        sInitTime.u32cSecond = 0;
        sInitTime.u32cDayOfWeek = RTC_TUESDAY;
        sInitTime.u8cClockDisplay = RTC_CLOCK_24;

        /* Hardware RTC initialize */
        if (RTC_Init() != E_RTC_SUCCESS)
        {
            LOG_E("[%s] failure!!", __func__);
        }

        /* Initialize the RTC timer */
        if (RTC_Open(&sInitTime) != E_RTC_SUCCESS)
        {
            LOG_E("Open Fail!!");
        }
    }

    /* Do RTC Calibration */
    RTC_Ioctl(0, RTC_IOC_SET_FREQUENCY, 0, 0);

    RTC_DisableInt(RTC_TICK_INT);
    RTC_DisableInt(RTC_ALARM_INT);

#if defined(RT_USING_ALARM)

    nu_rtc_alarm_reset();

    rt_hw_interrupt_install(IRQ_RTC, nu_rtc_isr, &device_rtc, "rtc");
    rt_hw_interrupt_umask(IRQ_RTC);

#endif

    return RT_EOK;
}

#if defined(RT_USING_ALARM)
/* Reset alarm settings to avoid the unwanted values remain in rtc registers. */
static void nu_rtc_alarm_reset(void)
{
    S_RTC_TIME_DATA_T alarm = {0};

    /* Reset alarm time and calendar. */
    alarm.u32Year        = RTC_YEAR2000;
    alarm.u32cMonth      = 1;
    alarm.u32cDay        = 1;
    alarm.u8cClockDisplay  = RTC_CLOCK_24;

    RTC_Write(RTC_ALARM_TIME, &alarm);

    /* Clear alarm flag for safe */
    RTC_CLEAR_ALARM_INT_FLAG();
}
#endif

/* rtc device driver initialise. */
static int rt_hw_rtc_init(void)
{
    rt_err_t ret;

    ret = rt_mutex_init(&s_rtc_lock, "rtc_lock", RT_IPC_FLAG_PRIO);
    RT_ASSERT(ret == RT_EOK);

    nu_rtc_init();

    /* register rtc device IO operations */
    device_rtc.type = RT_Device_Class_RTC;
#ifdef RT_USING_DEVICE_OPS
    device_rtc.ops  = &nu_rtc_ops;
#else
    device_rtc.init = NULL;
    device_rtc.open = NULL;
    device_rtc.close = NULL;
    device_rtc.control = nu_rtc_control;
    device_rtc.read = NULL;
    device_rtc.write = NULL;
#endif

    device_rtc.user_data = RT_NULL;
    device_rtc.rx_indicate = RT_NULL;
    device_rtc.tx_complete = RT_NULL;

    ret = rt_device_register(&device_rtc, "rtc", RT_DEVICE_FLAG_RDWR);

    return (int)ret;
}
INIT_BOARD_EXPORT(rt_hw_rtc_init);

static rt_err_t nu_rtc_is_date_valid(const time_t t)
{
    static struct tm tm_upper = RTC_TM_UPPER_BOUND;
    static struct tm tm_lower = RTC_TM_LOWER_BOUND;
    static time_t t_upper, t_lower;
    static rt_bool_t initialised = RT_FALSE;

    if (!initialised)
    {
        t_upper = timegm((struct tm *)&tm_upper);
        t_lower = timegm((struct tm *)&tm_lower);
        initialised = RT_TRUE;
    }

    /* check the date is supported by rtc. */
    if ((t > t_upper) || (t < t_lower))
        return -RT_EINVAL;

    return RT_EOK;
}

/* Register rt-thread device.control() entry. */
static rt_err_t nu_rtc_control(rt_device_t dev, int cmd, void *args)
{
    struct tm tm_out, tm_in;
    time_t *time;
    S_RTC_TIME_DATA_T hw_time = {0};
    rt_err_t ret = RT_EOK;

#if defined(RT_USING_ALARM)
    struct rt_rtc_wkalarm *wkalarm;
    S_RTC_TIME_DATA_T hw_alarm = {0};
#endif

    if ((dev == NULL) || (args == NULL))
        return -RT_EINVAL;

    rt_mutex_take(&s_rtc_lock, RT_WAITING_FOREVER);

    switch (cmd)
    {
    case RT_DEVICE_CTRL_RTC_GET_TIME:

        time = (time_t *)args;

        if (RTC_Read(RTC_CURRENT_TIME, &hw_time) != E_RTC_SUCCESS)
        {
            ret = -RT_ERROR;
            break;
        }

        tm_out.tm_year = CONV_TO_TM_YEAR(hw_time.u32Year);
        tm_out.tm_mon = CONV_TO_TM_MON(hw_time.u32cMonth);
        tm_out.tm_mday = hw_time.u32cDay;
        tm_out.tm_hour = hw_time.u32cHour;
        tm_out.tm_min = hw_time.u32cMinute;
        tm_out.tm_sec = hw_time.u32cSecond;
        tm_out.tm_wday = hw_time.u32cDayOfWeek;
        *time = timegm(&tm_out);

        break;

    case RT_DEVICE_CTRL_RTC_SET_TIME:

        time = (time_t *) args;

        if (nu_rtc_is_date_valid(*time) != RT_EOK)
        {
            ret = -RT_EINVAL;
            break;
        }

        gmtime_r(time, &tm_in);
        hw_time.u32Year = CONV_FROM_TM_YEAR(tm_in.tm_year);
        hw_time.u32cMonth = CONV_FROM_TM_MON(tm_in.tm_mon);
        hw_time.u32cDay = tm_in.tm_mday;
        hw_time.u32cHour = tm_in.tm_hour;
        hw_time.u32cMinute = tm_in.tm_min;
        hw_time.u32cSecond = tm_in.tm_sec;
        hw_time.u32cDayOfWeek = tm_in.tm_wday;
        hw_time.u8cClockDisplay = RTC_CLOCK_24;
        hw_time.u8cAmPm = 0;

        if (RTC_Write(RTC_CURRENT_TIME, &hw_time) != E_RTC_SUCCESS)
        {
            ret = -RT_ERROR;
        }

        break;

#if defined(RT_USING_ALARM)
    case RT_DEVICE_CTRL_RTC_GET_ALARM:

        wkalarm = (struct rt_rtc_wkalarm *) args;
        if (RTC_Read(RTC_ALARM_TIME, &hw_alarm) != E_RTC_SUCCESS)
        {
            ret = -RT_ERROR;
            break;
        }

        wkalarm->tm_hour = hw_alarm.u32cHour;
        wkalarm->tm_min = hw_alarm.u32cMinute;
        wkalarm->tm_sec = hw_alarm.u32cSecond;
        break;

    case RT_DEVICE_CTRL_RTC_SET_ALARM:

        wkalarm = (struct rt_rtc_wkalarm *) args;

        if (wkalarm->enable)
        {
            /* Readback current time from RTC register for valid date fields. */
            if (RTC_Read(RTC_CURRENT_TIME, &hw_alarm) != E_RTC_SUCCESS)
            {
                ret = -RT_ERROR;
                break;
            }

            hw_alarm.u32AlarmMaskHour = 0;
            hw_alarm.u32AlarmMaskMinute = 0;
            hw_alarm.u32AlarmMaskSecond = 0;

            hw_alarm.u32cHour = wkalarm->tm_hour;
            hw_alarm.u32cMinute = wkalarm->tm_min;
            hw_alarm.u32cSecond = wkalarm->tm_sec;

            if (RTC_Write(RTC_ALARM_TIME, &hw_alarm) != E_RTC_SUCCESS)
            {
                ret = -RT_ERROR;
                break;
            }
            RTC_EnableInt(RTC_ALARM_INT);
        }
        else
        {
            RTC_DisableInt(RTC_ALARM_INT);
            nu_rtc_alarm_reset();
        }

        break;
#endif

    default:
        ret = -RT_EINVAL;
        break;
    }

    rt_mutex_release(&s_rtc_lock);

    return ret;
}

#if defined(RT_USING_ALARM)
/* rtc interrupt entry */
static void nu_rtc_isr(int vector, void *param)
{
    if (RTC_GET_TICK_INT_FLAG())
    {
        RTC_CLEAR_TICK_INT_FLAG();
    }

    if (RTC_GET_ALARM_INT_FLAG())
    {
        RTC_CLEAR_ALARM_INT_FLAG();

        /* Send an alarm event to notify rt-thread alarm service. */
        rt_alarm_update(&device_rtc, (rt_uint32_t)NULL);
    }

}
#endif
