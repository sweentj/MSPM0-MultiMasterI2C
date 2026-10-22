#ifndef CB_DAC60501_H
#define CB_DAC60501_H

#include "product/common.h"

/* Task-only, owned by sensing. Hardware SPI2C must be tied low. A transfer is
 * one MSB-first 24-bit frame with active-low SYNC held for all three bytes.
 * Use SPI mode 2 (idle high, sample falling); the ADC needs mode 3, so the
 * board SPI layer must change phase with both chip-select signals inactive.
 * SPI has no readback/acknowledgment on this 3-wire device. */
cb_status_t cb_dac60501_init(void); /* Leaves DAC/reference powered down. */
cb_status_t cb_dac60501_write(uint16_t code); /* 0..4095; wakes output. */
cb_status_t cb_dac60501_power_down(void); /* Output -> ground through 1 kohm. */

/* Default: internal 2.5-V reference divided by 2, output buffer gain 2.
 * This gives nominal 0..2.5 V and adequate reference headroom at 3.3 V VDD.
 * Override at compile time if the analog circuit needs a different range. */
#ifndef CB_DAC60501_GAIN_REGISTER
#define CB_DAC60501_GAIN_REGISTER (0x0101u)
#endif

#endif
