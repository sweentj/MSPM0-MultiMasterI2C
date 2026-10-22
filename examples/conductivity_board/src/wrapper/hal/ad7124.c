#include "wrapper/hal/ad7124.h"
#include "wrapper/hal/board_hal.h"
#include "product/settings.h"
#include "config/project_config.h"

/* AD7124-4 Rev. E: register map and serial timing, pp. 50-53 and 79-92.
 * https://www.analog.com/media/en/technical-documentation/data-sheets/ad7124-4.pdf */
enum {
    REG_STATUS = 0x00, REG_CONTROL = 0x01, REG_DATA = 0x02,
    REG_ID = 0x05, REG_ERROR = 0x06, REG_ERROR_ENABLE = 0x07,
    REG_CHANNEL0 = 0x09,
    REG_CONFIG0 = 0x19, REG_FILTER0 = 0x21,
    CONTROL_CS_ENABLE = 0x0200, CONTROL_REFERENCE = 0x0100,
    MODE_SINGLE = 0x0004, MODE_STANDBY = 0x0008,
    STATUS_NOT_READY = 0x80, STATUS_ERROR = 0x40, STATUS_POR = 0x10,
    /* Conversion/saturation + SPI-ignore/clock-count/read/write checks.
     * SPI CRC stays off because it changes every transaction's framing. */
    ERROR_CHECKS = 0x030078, ERROR_REFERENCE = 0x000800
};

static bool initialized;
static bool configured;
static bool internal_reference;
static uint32_t last_error;

static cb_status_t write_register(uint8_t address, uint32_t value,
    size_t bytes, uint32_t timeout_ms)
{
    uint8_t frame[4];
    frame[0] = address;
    for (size_t i = 0; i < bytes; ++i) {
        frame[1u + i] = (uint8_t)(value >> (8u * (bytes - i - 1u)));
    }
    return cb_spi_transfer(CB_SPI_ADC, frame, NULL, bytes + 1u, timeout_ms);
}

static cb_status_t read_register(uint8_t address, size_t bytes,
    uint32_t *value, uint32_t timeout_ms)
{
    uint8_t tx[4] = { (uint8_t)(0x40u | address), 0, 0, 0 };
    uint8_t rx[4] = { 0 };
    cb_status_t status = cb_spi_transfer(CB_SPI_ADC, tx, rx,
        bytes + 1u, timeout_ms);
    if (status == CB_OK) {
        *value = 0;
        for (size_t i = 0; i < bytes; ++i) {
            *value = (*value << 8u) | rx[1u + i];
        }
    }
    return status;
}

cb_status_t cb_ad7124_init(void)
{
    const uint8_t reset[8] = { 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff };
    uint32_t value;
    initialized = false;
    configured = false;
    internal_reference = false;
    last_error = 0;
    cb_status_t status = cb_spi_transfer(CB_SPI_ADC, reset, NULL,
        sizeof(reset), CB_SPI_TIMEOUT_MS);
    if (status != CB_OK) return status;

    /* Reset takes 90 MCLK cycles; 2 ms exceeds this at the internal clock. */
    cb_delay_ms(2u);
    status = read_register(REG_ID, 1u, &value, CB_SPI_TIMEOUT_MS);
    if (status != CB_OK) return status;
    /* Fail explicitly for the wrong ADC or an absent/shorted SPI bus. */
    /* ADI's no-OS driver also identifies earlier standard/B-grade dies.
     * https://github.com/analogdevicesinc/no-OS/blob/master/drivers/adc/ad7124/ad7124.h */
    if (value != 0x04u && value != 0x06u && value != 0x07u)
        return CB_NOT_FOUND;

    status = write_register(REG_CONTROL, CONTROL_CS_ENABLE | MODE_STANDBY,
        2u, CB_SPI_TIMEOUT_MS);
    if (status != CB_OK) return status;
    /* Reading STATUS clears the expected power-on/reset flag. */
    status = read_register(REG_STATUS, 1u, &value, CB_SPI_TIMEOUT_MS);
    if (status != CB_OK) return status;
    if ((value & STATUS_ERROR) != 0u) {
        status = read_register(REG_ERROR, 3u, &last_error, CB_SPI_TIMEOUT_MS);
        return status == CB_OK ? CB_IO_ERROR : status;
    }
    initialized = true;
    return CB_OK;
}

cb_status_t cb_ad7124_standby(void)
{
    if (!initialized) return CB_NOT_CONFIGURED;
    /* Preserve all setup registers, but turn off the internal reference. */
    return write_register(REG_CONTROL, CONTROL_CS_ENABLE | MODE_STANDBY,
        2u, CB_SPI_TIMEOUT_MS);
}

cb_status_t cb_ad7124_configure(const cb_settings_t *settings)
{
    if (!cb_settings_valid(settings)) return CB_INVALID_ARGUMENT;
    if (!initialized) return CB_NOT_CONFIGURED;
    configured = false;
    cb_status_t status = cb_ad7124_standby();
    if (status != CB_OK) return status;
    status = write_register(REG_CONFIG0, settings->adc_config,
        2u, CB_SPI_TIMEOUT_MS);
    if (status != CB_OK) return status;
    status = write_register(REG_FILTER0, settings->adc_filter,
        3u, CB_SPI_TIMEOUT_MS);
    if (status != CB_OK) return status;
    status = write_register(REG_CHANNEL0, settings->adc_channel,
        2u, CB_SPI_TIMEOUT_MS);
    if (status != CB_OK) return status;
    internal_reference = (settings->adc_config & 0x18u) == 0x10u;
    uint32_t checks = ERROR_CHECKS;
    if ((settings->adc_config & 0x18u) < 0x10u) checks |= ERROR_REFERENCE;
    status = write_register(REG_ERROR_ENABLE, checks, 3u, CB_SPI_TIMEOUT_MS);
    if (status != CB_OK) return status;
    configured = true;
    return CB_OK;
}

static uint32_t transfer_budget(uint32_t start, uint32_t timeout_ms)
{
    uint32_t elapsed = cb_time_ms() - start; /* Unsigned wrap is intentional. */
    if (elapsed >= timeout_ms) return 0u;
    uint32_t remaining = timeout_ms - elapsed;
    return remaining < CB_SPI_TIMEOUT_MS ? remaining : CB_SPI_TIMEOUT_MS;
}

cb_status_t cb_ad7124_read_single(uint32_t *raw, uint32_t timeout_ms)
{
    if (raw == NULL || timeout_ms == 0u || timeout_ms > 0x7fffffffu)
        return CB_INVALID_ARGUMENT;
    if (!configured) return CB_NOT_CONFIGURED;
    last_error = 0;
    uint32_t start = cb_time_ms();
    uint32_t control = CONTROL_CS_ENABLE | MODE_SINGLE;
    if (internal_reference) control |= CONTROL_REFERENCE;
    uint32_t initial_budget = transfer_budget(start, timeout_ms);
    if (initial_budget == 0u) return CB_TIMEOUT;
    cb_status_t status = write_register(REG_CONTROL, control,
        2u, initial_budget);
    if (status != CB_OK) goto finish;

    /* Poll from task context; the CPU can schedule other tasks between reads. */
    for (;;) {
        cb_delay_ms(1u);
        uint32_t budget = transfer_budget(start, timeout_ms);
        if (budget == 0u) { status = CB_TIMEOUT; break; }
        uint32_t adc_status;
        status = read_register(REG_STATUS, 1u, &adc_status, budget);
        if (status != CB_OK) break;
        if ((adc_status & STATUS_POR) != 0u) {
            initialized = false;
            configured = false;
            return CB_NOT_CONFIGURED; /* Reset erased the channel/setup. */
        }
        if ((adc_status & STATUS_ERROR) != 0u) {
            budget = transfer_budget(start, timeout_ms);
            status = budget == 0u ? CB_TIMEOUT :
                read_register(REG_ERROR, 3u, &last_error, budget);
            if (status == CB_OK) status = CB_IO_ERROR;
            break;
        }
        if ((adc_status & STATUS_NOT_READY) == 0u) {
            budget = transfer_budget(start, timeout_ms);
            if (budget == 0u) { status = CB_TIMEOUT; break; }
            if ((adc_status & 0x0fu) != 0u) { status = CB_IO_ERROR; break; }
            status = read_register(REG_DATA, 3u, raw, budget);
            break;
        }
    }

finish:
    /* Single mode stops itself on completion; this also cancels timed-out work
     * and disables the internal reference. Cleanup adds at most one SPI timeout. */
    {
        cb_status_t cleanup = cb_ad7124_standby();
        return status == CB_OK ? cleanup : status;
    }
}

uint32_t cb_ad7124_last_error(void)
{
    return last_error;
}
