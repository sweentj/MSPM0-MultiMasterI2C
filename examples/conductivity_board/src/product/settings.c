#include "product/settings.h"

_Static_assert(CB_SETTINGS_BYTES == 16u,
    "Changing the settings wire format requires a new schema");

static void put16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t) value;
    bytes[1] = (uint8_t) (value >> 8);
}

static void put32(uint8_t *bytes, uint32_t value)
{
    for (unsigned i = 0; i < 4u; ++i) {
        bytes[i] = (uint8_t) (value >> (i * 8u));
    }
}

static uint16_t get16(const uint8_t *bytes)
{
    return (uint16_t) ((uint16_t) bytes[0] | ((uint16_t) bytes[1] << 8));
}

static uint32_t get32(const uint8_t *bytes)
{
    return (uint32_t) bytes[0] | ((uint32_t) bytes[1] << 8) |
        ((uint32_t) bytes[2] << 16) | ((uint32_t) bytes[3] << 24);
}

static bool adc_input_valid(unsigned input)
{
    /* AD7124-4 Table 74: external AIN0..7 and internal signals 16..29. */
    return input <= 7u || (input >= 16u && input <= 29u);
}

static bool adc_filter_valid(uint32_t value)
{
    unsigned filter = (unsigned) (value >> 21);
    unsigned post = (unsigned) ((value >> 17) & 7u);

    if ((value & 0xff00f800u) != 0u ||
        (filter != 0u && filter != 2u && filter != 4u &&
         filter != 5u && filter != 7u)) {
        return false;
    }
    if (filter == 7u) {
        return post == 2u || post == 3u || post == 5u || post == 6u;
    }
    return (value & 0x7ffu) != 0u;
}

void cb_settings_defaults(cb_settings_t *settings)
{
    if (settings != NULL) {
        *settings = (cb_settings_t) {
            .dac_code = CB_DEFAULT_DAC_CODE,
            .conversion_timeout_ms = CB_DEFAULT_TIMEOUT_MS,
            .measurement_period_ms = 0u,
            .adc_channel = CB_DEFAULT_ADC_CHANNEL,
            .adc_config = CB_DEFAULT_ADC_CONFIG,
            .adc_filter = CB_DEFAULT_ADC_FILTER
        };
    }
}

bool cb_settings_valid(const cb_settings_t *settings)
{
    if (settings == NULL) {
        return false;
    }
    /* One configured channel and setup 0; ADC driver configures setup 0 only.
     * Bounds keep operations within the watchdog deadline and tick arithmetic
     * within one day. These are application limits, not ADC hardware limits. */
    return settings->dac_code <= 4095u &&
        settings->conversion_timeout_ms > 0u &&
        settings->conversion_timeout_ms <= 2000u &&
        settings->measurement_period_ms <= 86400000u &&
        (settings->measurement_period_ms == 0u ||
         settings->measurement_period_ms >= settings->conversion_timeout_ms) &&
        (settings->adc_channel & 0xfc00u) == 0x8000u &&
        adc_input_valid((settings->adc_channel >> 5) & 0x1fu) &&
        adc_input_valid(settings->adc_channel & 0x1fu) &&
        (settings->adc_config & 0xf000u) == 0u &&
        adc_filter_valid(settings->adc_filter);
}

void cb_settings_encode(const cb_settings_t *settings,
    uint8_t bytes[CB_SETTINGS_BYTES])
{
    if (settings == NULL || bytes == NULL) {
        return;
    }
    /* Version-1 settings are exactly 16 bytes, with no structure padding:
     * DAC16, timeout16, period32, channel16, config16, filter32; all LE. */
    put16(bytes, settings->dac_code);
    put16(bytes + 2, settings->conversion_timeout_ms);
    put32(bytes + 4, settings->measurement_period_ms);
    put16(bytes + 8, settings->adc_channel);
    put16(bytes + 10, settings->adc_config);
    put32(bytes + 12, settings->adc_filter);
}

cb_status_t cb_settings_decode(const uint8_t *bytes, size_t length,
    cb_settings_t *settings)
{
    cb_settings_t decoded;

    if (bytes == NULL || settings == NULL || length != CB_SETTINGS_BYTES) {
        return CB_INVALID_ARGUMENT;
    }
    decoded.dac_code = get16(bytes);
    decoded.conversion_timeout_ms = get16(bytes + 2);
    decoded.measurement_period_ms = get32(bytes + 4);
    decoded.adc_channel = get16(bytes + 8);
    decoded.adc_config = get16(bytes + 10);
    decoded.adc_filter = get32(bytes + 12);
    if (!cb_settings_valid(&decoded)) {
        return CB_INVALID_ARGUMENT;
    }
    *settings = decoded;
    return CB_OK;
}
