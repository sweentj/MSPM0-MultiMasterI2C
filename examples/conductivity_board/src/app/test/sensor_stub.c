#include "app/test/sensor_stub.h"
#include "product/settings.h"
#include "config/project_config.h"

#if CB_USE_SENSOR_STUBS
#include "wrapper/hal/board_hal.h"
#endif

cb_status_t cb_sensor_stub_read(const cb_settings_t *settings,
    uint32_t sample_number, uint32_t *raw_adc)
{
    if (!cb_settings_valid(settings) || raw_adc == NULL) {
        return CB_INVALID_ARGUMENT;
    }
#if CB_USE_SENSOR_STUBS
    cb_delay_ms(10u);
    *raw_adc = (0x800000u + (uint32_t) settings->dac_code * 16u +
        (sample_number & 0xffu)) & 0xffffffu;
    return CB_OK;
#else
    (void) sample_number;
    return CB_NOT_CONFIGURED;
#endif
}
