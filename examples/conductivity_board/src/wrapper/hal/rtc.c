#include "wrapper/hal/rtc.h"
#include "config/board_config.h"

static bool initialized;
static bool time_valid;

static bool leap_year(uint16_t year)
{
    return (year % 4u == 0u) &&
        ((year % 100u != 0u) || (year % 400u == 0u));
}

static uint8_t month_days(uint16_t year, uint8_t month)
{
    static const uint8_t days[12] = { 31, 28, 31, 30, 31, 30,
        31, 31, 30, 31, 30, 31 };
    return (uint8_t)(days[month - 1u] +
        ((month == 2u && leap_year(year)) ? 1u : 0u));
}

static bool datetime_valid(const cb_datetime_t *time)
{
    return time != NULL && time->year >= 2000u && time->year <= 2099u &&
        time->month >= 1u && time->month <= 12u && time->day >= 1u &&
        time->day <= month_days(time->year, time->month) &&
        time->hour < 24u && time->minute < 60u && time->second < 60u;
}

static uint8_t weekday(const cb_datetime_t *time)
{
    /* Sunday=0. 2000-01-01 was Saturday. Count full days from that date. */
    uint32_t days = (uint32_t)(time->year - 2000u) * 365u;
    days += (time->year - 1u) / 4u - 1999u / 4u;
    for (uint8_t month = 1u; month < time->month; ++month)
        days += month_days(time->year, month);
    return (uint8_t)((days + time->day - 1u + 6u) % 7u);
}

static void lazy_init(void)
{
    if (initialized) return;
    /* Board init enables register access. Without LFXT/LFCLK_IN configured,
     * RTC_B automatically uses LFOSC. Do not reset LFSS: IWDT shares it. */
    DL_RTC_B_disableInterrupt(RTC_B, UINT32_MAX);
    DL_RTC_B_disableCalendarAlarm1(RTC_B);
    DL_RTC_B_enableClockControl(RTC_B);
    DL_RTC_B_enableDebugMode(RTC_B); /* Calendar continues during debug halt. */
    /* DriverLib's setClockFormat ORs the field, so explicitly clear BCD first
     * in case a debugger/previous firmware left the retained calendar in BCD. */
    DL_Common_updateReg(&RTC_B->CTL, DL_RTC_B_FORMAT_BINARY,
        RTC_CTL_RTCBCD_MASK);
    DL_RTC_B_Calendar initial = {
        .year = 2000u, .month = 1u, .dayOfMonth = 1u, .dayOfWeek = 6u,
        .hours = 0u, .minutes = 0u, .seconds = 0u
    };
    DL_RTC_B_initCalendar(RTC_B, initial, DL_RTC_B_FORMAT_BINARY);
    /* Calendar writes cross into RTCCLK in 2..3 cycles. Never write the same
     * field again before that completes (e.g. first call is SET_TIME). */
    cb_delay_ms(1u);
    initialized = true;
    time_valid = false;
}

static bool wait_for_read_window(void)
{
    /* The hardware keep-out window lasts about 4 ms before a second rollover.
     * Three attempts keep a failed clock from hanging the comms task. */
    for (unsigned attempt = 0u; attempt < 3u; ++attempt) {
        if (DL_RTC_B_isSafeToRead(RTC_B)) return true;
        cb_delay_ms(5u);
    }
    return false;
}

cb_status_t cb_rtc_get(cb_datetime_t *time)
{
    if (time == NULL) return CB_INVALID_ARGUMENT;
    *time = (cb_datetime_t){ .valid = false };
    lazy_init();
    if (!time_valid) return CB_NOT_CONFIGURED;
    for (unsigned attempt = 0u; attempt < 3u; ++attempt) {
        if (!DL_RTC_B_isSafeToRead(RTC_B)) { cb_delay_ms(5u); continue; }
        DL_RTC_B_Calendar calendar = DL_RTC_B_getCalendarTime(RTC_B);
        uint8_t second_after = DL_RTC_B_getCalendarSecondsBinary(RTC_B);
        if (!DL_RTC_B_isSafeToRead(RTC_B) ||
            calendar.seconds != second_after) continue;
        cb_datetime_t result = {
            .year = calendar.year, .month = calendar.month,
            .day = calendar.dayOfMonth, .hour = calendar.hours,
            .minute = calendar.minutes, .second = calendar.seconds,
            .valid = true
        };
        if (!datetime_valid(&result)) {
            time_valid = false;
            return CB_CORRUPT;
        }
        *time = result;
        return CB_OK;
    }
    return CB_BUSY;
}

cb_status_t cb_rtc_set(const cb_datetime_t *time)
{
    if (!datetime_valid(time)) return CB_INVALID_ARGUMENT;
    lazy_init();
    if (!wait_for_read_window()) return CB_BUSY;
    DL_RTC_B_Calendar calendar = {
        .year = time->year, .month = time->month, .dayOfMonth = time->day,
        .dayOfWeek = weekday(time), .hours = time->hour,
        .minutes = time->minute, .seconds = time->second
    };
    /* initCalendar combines weekday/day-of-month into ONE DAY write. Separate
     * DriverLib setters would overwrite that same register before sync. */
    DL_RTC_B_initCalendar(RTC_B, calendar, DL_RTC_B_FORMAT_BINARY);
    cb_delay_ms(1u);
    time_valid = true;
    return CB_OK;
}

cb_status_t cb_rtc_set_daily_alarm(uint8_t hour, uint8_t minute)
{
    if (hour >= 24u || minute >= 60u) return CB_INVALID_ARGUMENT;
    lazy_init();
    if (!time_valid) return CB_NOT_CONFIGURED;
    DL_RTC_B_disableInterrupt(RTC_B, DL_RTC_B_INTERRUPT_CALENDAR_ALARM1);
    DL_RTC_B_disableCalendarAlarm1(RTC_B);
    /* Compare hours/minutes only, so the alarm repeats every day. */
    DL_RTC_B_setAlarm1HoursBinary(RTC_B, hour);
    DL_RTC_B_setAlarm1MinutesBinary(RTC_B, minute);
    cb_delay_ms(1u);
    DL_RTC_B_enableAlarm1HoursBinary(RTC_B);
    DL_RTC_B_enableAlarm1MinutesBinary(RTC_B);
    cb_delay_ms(1u);
    DL_RTC_B_clearInterruptStatus(RTC_B, DL_RTC_B_INTERRUPT_CALENDAR_ALARM1);
    NVIC_SetPriority(LFSS_INT_IRQn, 2u);
    NVIC_ClearPendingIRQ(LFSS_INT_IRQn);
    DL_RTC_B_enableInterrupt(RTC_B, DL_RTC_B_INTERRUPT_CALENDAR_ALARM1);
    NVIC_EnableIRQ(LFSS_INT_IRQn);
    return CB_OK;
}

void cb_rtc_cancel_alarm(void)
{
    if (!initialized) return;
    DL_RTC_B_disableInterrupt(RTC_B, DL_RTC_B_INTERRUPT_CALENDAR_ALARM1);
    DL_RTC_B_disableCalendarAlarm1(RTC_B);
    DL_RTC_B_clearInterruptStatus(RTC_B, DL_RTC_B_INTERRUPT_CALENDAR_ALARM1);
}

__attribute__((weak)) void cb_rtc_alarm_from_isr(void) { }

void LFSS_IRQHandler(void)
{
    /* Reading IIDX acknowledges one event. No interrupt-handler loops. */
    if (DL_RTC_B_getPendingInterrupt(RTC_B) == DL_RTC_B_IIDX_ALARM1)
        cb_rtc_alarm_from_isr();
}
