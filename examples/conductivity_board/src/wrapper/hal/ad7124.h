#ifndef CB_AD7124_H
#define CB_AD7124_H

#include "product/common.h"

/* Task-only, single owner (the sensing task). SPI mode 3. Frames include the command
 * byte and keep CS low throughout. This small driver uses CH0 and setup 0,
 * internal clock, low-power mode, and status polling; no SPI CRC or sequencer.
 * Raw data stays in the ADC's native 24-bit coding, not signed/voltage units. */
cb_status_t cb_ad7124_init(void);
cb_status_t cb_ad7124_configure(const cb_settings_t *settings);
cb_status_t cb_ad7124_read_single(uint32_t *raw, uint32_t timeout_ms);
cb_status_t cb_ad7124_standby(void);
uint32_t cb_ad7124_last_error(void);

#endif
