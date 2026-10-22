#include "app/app.h"
#include "wrapper/hal/board_hal.h"
#include "FreeRTOS.h"
#include "task.h"

int main(void)
{
    cb_board_init();
    if (!cb_app_init()) {
        /* Initialization failed before interrupts or host access are enabled. */
        for (;;) {
        }
    }

    vTaskStartScheduler();
    /* Static allocation means this normally indicates an invalid RTOS setup. */
    for (;;) {
    }
}
