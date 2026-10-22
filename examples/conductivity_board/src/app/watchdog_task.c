#include "app/app_internal.h"
#include "wrapper/hal/board_hal.h"

void cb_watchdog_task(void *argument)
{
    bool healthy = true;
    (void) argument;
    cb_watchdog_start();

    for (;;) {
        /* Latch failure. A stalled task resuming later must not hide the fault.
         * Initial timestamps provide one deadline for every task to start. */
        healthy = healthy && cb_app_tasks_healthy();
        if (healthy) {
            cb_watchdog_feed();
        }
        vTaskDelay(cb_health_wait());
    }
}
