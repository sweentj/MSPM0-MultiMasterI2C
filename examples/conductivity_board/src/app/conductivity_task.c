#include "app/app_internal.h"
#include "product/conductivity_hooks.h"

void cb_conductivity_task(void *argument)
{
    (void) argument;
    for (;;) {
        cb_measure_request_t request;
        cb_measure_result_t result = {0};

        cb_app_heartbeat(CB_HEALTH_CONDUCTIVITY);
        if (xQueueReceive(cb_measure_requests, &request,
                cb_health_wait()) != pdPASS) {
            continue;
        }
        result.request_id = request.request_id;
#if CB_USE_SENSOR_STUBS
        result.sample.status = CB_OK;
#else
        result.sample.status = cb_conductivity_prepare(&request.settings);
#endif
        if (result.sample.status == CB_OK) {
            if (xQueueSend(cb_sense_requests, &request, 0u) != pdPASS) {
                result.sample.status = CB_QUEUE_FULL;
            } else {
                /* The sensing task has bounded hardware operations. Its own
                 * heartbeat stops if it hangs, causing a watchdog reset. */
                do {
                    cb_app_heartbeat(CB_HEALTH_CONDUCTIVITY);
                } while (xQueueReceive(cb_sense_results, &result,
                    cb_health_wait()) != pdPASS);
            }
        }
#if !CB_USE_SENSOR_STUBS
        /* Also called on failure so project-specific excitation can be stopped.
         * Preserve the original sensing error if cleanup reports another one. */
        cb_status_t finished = cb_conductivity_finish(&request.settings,
            &result.sample);
        if (result.sample.status == CB_OK) {
            result.sample.status = finished;
        }
#endif
        cb_app_heartbeat(CB_HEALTH_CONDUCTIVITY);
        BaseType_t sent = xQueueSend(cb_measure_results, &result,
            cb_health_wait());
        configASSERT(sent == pdPASS);
        (void) sent;
        cb_comms_notify();
    }
}
