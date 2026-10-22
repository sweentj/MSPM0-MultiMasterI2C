#include "app/app_internal.h"
#include "product/settings.h"
#include "product/settings_store.h"
#include "wrapper/hal/board_hal.h"

void cb_memory_task(void *argument)
{
    static const cb_store_io_t storage = {
        .read = cb_flash_read,
        .erase = cb_flash_erase,
        .program = cb_flash_program
    };
    cb_memory_result_t result = {.startup_load = true};
    uint32_t generation;
    (void) argument;

    cb_app_heartbeat(CB_HEALTH_MEMORY);
    cb_settings_defaults(&result.settings);
    result.status = cb_store_load(&storage, &result.settings, &generation);
    BaseType_t sent = xQueueSend(cb_memory_results, &result, cb_health_wait());
    configASSERT(sent == pdPASS);
    (void) sent;
    cb_comms_notify();

    for (;;) {
        cb_memory_request_t request;

        cb_app_heartbeat(CB_HEALTH_MEMORY);
        if (xQueueReceive(cb_memory_requests, &request,
                cb_health_wait()) != pdPASS) {
            continue;
        }
        result.startup_load = false;
        result.request_id = request.request_id;
        result.settings = request.settings;
        result.status = cb_store_save(&storage, &request.settings);
        cb_app_heartbeat(CB_HEALTH_MEMORY);
        sent = xQueueSend(cb_memory_results, &result, cb_health_wait());
        configASSERT(sent == pdPASS);
        (void) sent;
        cb_comms_notify();
    }
}
