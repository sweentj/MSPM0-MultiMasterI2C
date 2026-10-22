#include "wrapper/hal/board_hal.h"
#include "config/board_config.h"

static bool started;

void cb_watchdog_start(void)
{
    if (started) return;
    /* Independent LFSS watchdog: 2^18 / 32768 = 8 s nominal. This exceeds the
     * 4 s software health deadline. Clock tolerance affects the actual period.
     * It pauses at debugger halt; use enableFreeRun for production if desired. */
    DL_IWDT_disableWriteProtect(LFSS);
    DL_IWDT_disableModule(LFSS);
    DL_IWDT_disableFreeRun(LFSS);
    DL_IWDT_setClockDivider(LFSS, DL_IWDT_CLOCK_DIVIDE_1);
    DL_IWDT_setTimerPeriod(LFSS, DL_IWDT_TIMER_PERIOD_18_BITS);
    DL_IWDT_restart(LFSS);
    DL_IWDT_enableModule(LFSS);
    /* The restart register remains writable while configuration is protected. */
    DL_IWDT_enableWriteProtect(LFSS);
    started = true;
}

void cb_watchdog_feed(void)
{
    /* Only the watchdog task calls this after checking every task heartbeat. */
    if (started) DL_IWDT_restart(LFSS);
}
