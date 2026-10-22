#ifndef CB_RTC_H
#define CB_RTC_H

#include "wrapper/hal/board_hal.h"

/* Task-only; the comms task owns RTC operations. Time is valid only after a
 * successful SET_TIME in this boot. LFOSC is the initial clock source, so
 * accuracy is oscillator-limited; use a crystal/calibration for real logging.
 * Calendar is binary, 24-hour, Gregorian, years 2000..2099. */

/* Optional daily alarm at hour:minute (seconds=0). Call after the scheduler
 * starts. Alarm1 uses the shared LFSS IRQ; integrate LFSS_IRQHandler if the
 * host project already owns that vector. */
cb_status_t cb_rtc_set_daily_alarm(uint8_t hour, uint8_t minute);
void cb_rtc_cancel_alarm(void);

/* Weak no-op hook. An override may use FreeRTOS ...FromISR APIs and yield;
 * it must acknowledge no hardware, perform no blocking work, and contain no
 * polling loop. LFSS IRQ priority is 2, matching the other project IRQs. */
void cb_rtc_alarm_from_isr(void);

#endif
