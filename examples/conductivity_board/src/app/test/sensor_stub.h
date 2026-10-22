#ifndef CB_SENSOR_STUB_H
#define CB_SENSOR_STUB_H

#include "product/common.h"

/* Explicit test backend only; these numbers are not ADC measurements. */
cb_status_t cb_sensor_stub_read(const cb_settings_t *settings,
    uint32_t sample_number, uint32_t *raw_adc);

#endif
