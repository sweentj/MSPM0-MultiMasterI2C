#ifndef CB_COMMON_H
#define CB_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    CB_OK = 0,
    CB_BUSY = 1,
    CB_INVALID_ARGUMENT = 2,
    CB_TIMEOUT = 3,
    CB_IO_ERROR = 4,
    CB_NOT_CONFIGURED = 5,
    CB_NOT_FOUND = 6,
    CB_CORRUPT = 7,
    CB_QUEUE_FULL = 8,
    CB_UNSUPPORTED = 9
} cb_status_t;

typedef struct {
    uint16_t year;
    uint8_t month, day, hour, minute, second;
    bool valid;
} cb_datetime_t;

typedef struct {
    uint16_t dac_code;
    uint16_t conversion_timeout_ms;
    uint32_t measurement_period_ms; /* Zero disables periodic acquisition. */
    uint16_t adc_channel;
    uint16_t adc_config;
    uint32_t adc_filter;
} cb_settings_t;

typedef struct {
    uint32_t raw_adc;
    uint32_t sample_number;
    cb_status_t status;
} cb_sample_t;

#endif
