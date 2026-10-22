#include "product/conductivity_hooks.h"
#include "product/settings.h"

cb_status_t cb_conductivity_prepare(const cb_settings_t *settings)
{
    if (!cb_settings_valid(settings)) {
        return CB_INVALID_ARGUMENT;
    }
#if CB_SENSOR_PROFILE_CONFIRMED
    /* Add project-specific excitation and settling here. The sensing task owns
     * SPI and performs the requested DAC/ADC operation after this returns. */
    return CB_OK;
#else
    return CB_NOT_CONFIGURED;
#endif
}

cb_status_t cb_conductivity_finish(const cb_settings_t *settings,
    cb_sample_t *sample)
{
    if (!cb_settings_valid(settings) || sample == NULL) {
        return CB_INVALID_ARGUMENT;
    }
#if CB_SENSOR_PROFILE_CONFIRMED
    /* Raw ADC data is deliberately not labelled conductivity. Implement cell
     * calibration, temperature compensation and units before adding that API. */
    return sample->status;
#else
    return CB_NOT_CONFIGURED;
#endif
}
