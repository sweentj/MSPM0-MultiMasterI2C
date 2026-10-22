#include "app/app_internal.h"
#include "app/test/sensor_stub.h"
#include "wrapper/hal/ad7124.h"
#include "wrapper/hal/dac60501.h"

#if !CB_USE_SENSOR_STUBS
static cb_status_t read_sensor(const cb_settings_t *settings, uint32_t *raw)
{
    /* Reinitializing is deliberate: each request can recover from a previous
     * sensor power loss, and starts from a known state on the shared SPI bus. */
    cb_status_t status = cb_ad7124_init();
    bool adc_ready = status == CB_OK;
    bool dac_ready = false;

    if (status == CB_OK) {
        status = cb_dac60501_init();
        dac_ready = status == CB_OK;
    }
    if (status == CB_OK) {
        status = cb_ad7124_configure(settings);
    }
    if (status == CB_OK) {
        status = cb_dac60501_write(settings->dac_code);
    }
    if (status == CB_OK) {
        status = cb_ad7124_read_single(raw, settings->conversion_timeout_ms);
    }

    if (adc_ready) {
        cb_status_t stopped = cb_ad7124_standby();
        if (status == CB_OK) {
            status = stopped;
        }
    }
    if (dac_ready) {
        cb_status_t stopped = cb_dac60501_power_down();
        if (status == CB_OK) {
            status = stopped;
        }
    }
    return status;
}
#endif

void cb_sensing_task(void *argument)
{
    uint32_t sample_number = 0u;
    (void) argument;

    for (;;) {
        cb_measure_request_t request;
        cb_measure_result_t result = {0};

        cb_app_heartbeat(CB_HEALTH_SENSING);
        if (xQueueReceive(cb_sense_requests, &request,
                cb_health_wait()) != pdPASS) {
            continue;
        }
        result.request_id = request.request_id;
        result.sample.sample_number = ++sample_number;
#if CB_USE_SENSOR_STUBS
        result.sample.status = cb_sensor_stub_read(&request.settings,
            result.sample.sample_number, &result.sample.raw_adc);
#else
        result.sample.status = read_sensor(&request.settings,
            &result.sample.raw_adc);
#endif
        cb_app_heartbeat(CB_HEALTH_SENSING);
        BaseType_t sent = xQueueSend(cb_sense_results, &result,
            cb_health_wait());
        configASSERT(sent == pdPASS);
        (void) sent;
    }
}
