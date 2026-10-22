#include "wrapper/hal/dac60501.h"
#include "wrapper/hal/board_hal.h"
#include "config/project_config.h"

/* TI SBAS794E, SPI framing and register map, pp. 23 and 29-32.
 * https://www.ti.com/lit/ds/symlink/dac60501.pdf */
enum { REG_SYNC = 0x02, REG_CONFIG = 0x03, REG_GAIN = 0x04, REG_DAC = 0x08 };
enum { CONFIG_POWER_DOWN = 0x0101 };
static bool initialized;
static bool powered_down;

static cb_status_t write_register(uint8_t address, uint16_t data)
{
    uint8_t frame[3] = { address, (uint8_t)(data >> 8u), (uint8_t)data };
    cb_status_t status = cb_spi_transfer(CB_SPI_DAC, frame, NULL,
        sizeof(frame), CB_SPI_TIMEOUT_MS);
    if (status != CB_OK) initialized = false; /* Hardware state is uncertain. */
    return status;
}

cb_status_t cb_dac60501_init(void)
{
    initialized = false;
    powered_down = true;
    if ((CB_DAC60501_GAIN_REGISTER & ~0x0101u) != 0u)
        return CB_INVALID_ARGUMENT;
    cb_status_t status = write_register(REG_CONFIG, CONFIG_POWER_DOWN);
    if (status != CB_OK) return status;
    status = write_register(REG_SYNC, 0u); /* Immediate output updates. */
    if (status != CB_OK) return status;
    status = write_register(REG_GAIN, CB_DAC60501_GAIN_REGISTER);
    if (status != CB_OK) return status;
    status = write_register(REG_DAC, 0u); /* Safe code before output enable. */
    if (status != CB_OK) return status;
    initialized = true;
    return CB_OK;
}

cb_status_t cb_dac60501_write(uint16_t code)
{
    if (code > 4095u) return CB_INVALID_ARGUMENT;
    if (!initialized) return CB_NOT_CONFIGURED;
    /* The 12-bit code occupies DAC_DATA[15:4], not [11:0]. */
    cb_status_t status = write_register(REG_DAC, (uint16_t)(code << 4u));
    if (status != CB_OK) return status;
    if (powered_down) {
        status = write_register(REG_CONFIG, 0u); /* Reference + output on. */
        if (status != CB_OK) return status;
        powered_down = false;
        cb_delay_ms(1u); /* Conservative wake/reference settling guard. */
    }
    return CB_OK;
}

cb_status_t cb_dac60501_power_down(void)
{
    if (!initialized) return CB_NOT_CONFIGURED;
    cb_status_t status = write_register(REG_CONFIG, CONFIG_POWER_DOWN);
    if (status == CB_OK) powered_down = true;
    return status;
}
