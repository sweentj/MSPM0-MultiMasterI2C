#ifndef CB_CONDUCTIVITY_HOOKS_H
#define CB_CONDUCTIVITY_HOOKS_H

#include "product/common.h"

/* Extend these hooks with the board's excitation/settling sequence and any
 * conversion/compensation algorithm. The supplied result remains raw ADC data.
 * Acquisition stays disabled until the analog profile is explicitly confirmed. */
cb_status_t cb_conductivity_prepare(const cb_settings_t *settings);
cb_status_t cb_conductivity_finish(const cb_settings_t *settings,
    cb_sample_t *sample);

#endif
