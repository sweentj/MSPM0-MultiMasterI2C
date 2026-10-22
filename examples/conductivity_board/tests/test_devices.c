#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "wrapper/hal/ad7124.h"
#include "wrapper/hal/dac60501.h"
#include "wrapper/hal/pca9615.h"
#include "config/project_config.h"
#include "product/settings.h"

/* Scripted SPI frames: these expectations check bytes on the wire rather than
 * reaching into driver internals. No FreeRTOS or vendor SDK is needed. */
typedef struct {
    cb_spi_device_t device;
    size_t length;
    uint8_t tx[8], rx[8];
    cb_status_t result;
} exchange_t;
static exchange_t exchanges[64];
static size_t expected_count, exchange_index;
static uint32_t now_ms;

static void expect_frame(cb_spi_device_t device, const uint8_t *tx,
    const uint8_t *rx, size_t length, cb_status_t result)
{
    assert(expected_count < sizeof(exchanges) / sizeof(exchanges[0]));
    exchange_t *item = &exchanges[expected_count++];
    *item = (exchange_t){ .device = device, .length = length, .result = result };
    assert(length <= sizeof(item->tx));
    memcpy(item->tx, tx, length);
    if (rx != NULL) memcpy(item->rx, rx, length);
}

cb_status_t cb_spi_transfer(cb_spi_device_t device, const uint8_t *tx,
    uint8_t *rx, size_t length, uint32_t timeout_ms)
{
    assert(exchange_index < expected_count);
    const exchange_t *item = &exchanges[exchange_index++];
    assert(device == item->device && length == item->length);
    assert(memcmp(tx, item->tx, length) == 0);
    assert(timeout_ms != 0u && timeout_ms <= CB_SPI_TIMEOUT_MS);
    if (rx != NULL) memcpy(rx, item->rx, length);
    return item->result;
}

void cb_delay_ms(uint32_t milliseconds) { now_ms += milliseconds; }
uint32_t cb_time_ms(void) { return now_ms; }

static void done(void)
{
    assert(exchange_index == expected_count);
    exchange_index = expected_count = 0;
}

static void expect_write(cb_spi_device_t device, uint8_t address,
    uint32_t value, unsigned bytes, cb_status_t result)
{
    uint8_t tx[4] = { address, 0, 0, 0 };
    for (unsigned i = 0; i < bytes; ++i)
        tx[1u + i] = (uint8_t)(value >> (8u * (bytes - 1u - i)));
    expect_frame(device, tx, NULL, bytes + 1u, result);
}

static void expect_adc_read(uint8_t address, uint32_t value, unsigned bytes)
{
    uint8_t tx[4] = { (uint8_t)(address | 0x40u), 0, 0, 0 };
    uint8_t rx[4] = { 0 };
    for (unsigned i = 0; i < bytes; ++i)
        rx[1u + i] = (uint8_t)(value >> (8u * (bytes - 1u - i)));
    expect_frame(CB_SPI_ADC, tx, rx, bytes + 1u, CB_OK);
}

static void expect_reset(uint8_t id)
{
    const uint8_t reset[8] = { 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff };
    expect_frame(CB_SPI_ADC, reset, NULL, sizeof(reset), CB_OK);
    expect_adc_read(0x05u, id, 1u);
}

static void init_adc(void)
{
    expect_reset(0x07u);
    expect_write(CB_SPI_ADC, 0x01u, 0x0208u, 2u, CB_OK);
    expect_adc_read(0x00u, 0x90u, 1u); /* Expected initial POR flag. */
    assert(cb_ad7124_init() == CB_OK);
    done();
}

static void configure_adc(void)
{
    cb_settings_t settings;
    cb_settings_defaults(&settings);
    settings.adc_config = 0x0870u;
    expect_write(CB_SPI_ADC, 0x01u, 0x0208u, 2u, CB_OK);
    expect_write(CB_SPI_ADC, 0x19u, settings.adc_config, 2u, CB_OK);
    expect_write(CB_SPI_ADC, 0x21u, settings.adc_filter, 3u, CB_OK);
    expect_write(CB_SPI_ADC, 0x09u, settings.adc_channel, 2u, CB_OK);
    expect_write(CB_SPI_ADC, 0x07u, 0x030078u, 3u, CB_OK);
    assert(cb_ad7124_configure(&settings) == CB_OK);
    done();
}

static void test_adc(void)
{
    uint32_t raw = 0xdeadbeefu;
    expect_reset(0xffu);
    assert(cb_ad7124_init() == CB_NOT_FOUND);
    assert(cb_ad7124_read_single(&raw, 10u) == CB_NOT_CONFIGURED);
    done();
    init_adc();
    configure_adc();

    expect_write(CB_SPI_ADC, 0x01u, 0x0304u, 2u, CB_OK);
    expect_adc_read(0x00u, 0x80u, 1u);
    expect_adc_read(0x00u, 0x00u, 1u);
    expect_adc_read(0x02u, 0x123456u, 3u);
    expect_write(CB_SPI_ADC, 0x01u, 0x0208u, 2u, CB_OK);
    assert(cb_ad7124_read_single(&raw, 20u) == CB_OK);
    assert(raw == 0x123456u);
    done();

    raw = 0xdeadbeefu;
    expect_write(CB_SPI_ADC, 0x01u, 0x0304u, 2u, CB_OK);
    expect_adc_read(0x00u, 0xc0u, 1u);
    expect_adc_read(0x06u, 0x020000u, 3u);
    expect_write(CB_SPI_ADC, 0x01u, 0x0208u, 2u, CB_OK);
    assert(cb_ad7124_read_single(&raw, 20u) == CB_IO_ERROR);
    assert(raw == 0xdeadbeefu && cb_ad7124_last_error() == 0x020000u);
    done();

    now_ms = UINT32_MAX - 1u; /* Deadline math must survive tick wrap. */
    expect_write(CB_SPI_ADC, 0x01u, 0x0304u, 2u, CB_OK);
    expect_adc_read(0x00u, 0x80u, 1u);
    expect_adc_read(0x00u, 0x80u, 1u);
    expect_write(CB_SPI_ADC, 0x01u, 0x0208u, 2u, CB_OK);
    assert(cb_ad7124_read_single(&raw, 3u) == CB_TIMEOUT);
    assert(raw == 0xdeadbeefu);
    done();

    expect_write(CB_SPI_ADC, 0x01u, 0x0304u, 2u, CB_OK);
    expect_adc_read(0x00u, 0x90u, 1u);
    assert(cb_ad7124_read_single(&raw, 20u) == CB_NOT_CONFIGURED);
    assert(cb_ad7124_read_single(&raw, 20u) == CB_NOT_CONFIGURED);
    assert(cb_ad7124_read_single(NULL, 20u) == CB_INVALID_ARGUMENT);
    done();
}

static void test_dac(void)
{
    assert(cb_dac60501_write(4096u) == CB_INVALID_ARGUMENT);
    expect_write(CB_SPI_DAC, 0x03u, 0x0101u, 2u, CB_OK);
    expect_write(CB_SPI_DAC, 0x02u, 0u, 2u, CB_OK);
    expect_write(CB_SPI_DAC, 0x04u, CB_DAC60501_GAIN_REGISTER, 2u, CB_OK);
    expect_write(CB_SPI_DAC, 0x08u, 0u, 2u, CB_OK);
    assert(cb_dac60501_init() == CB_OK);
    done();

    expect_write(CB_SPI_DAC, 0x08u, 0xabc0u, 2u, CB_OK);
    expect_write(CB_SPI_DAC, 0x03u, 0u, 2u, CB_OK);
    assert(cb_dac60501_write(0xabcu) == CB_OK);
    done();
    expect_write(CB_SPI_DAC, 0x08u, 0x1230u, 2u, CB_OK);
    assert(cb_dac60501_write(0x123u) == CB_OK);
    done();
    expect_write(CB_SPI_DAC, 0x03u, 0x0101u, 2u, CB_OK);
    assert(cb_dac60501_power_down() == CB_OK);
    done();
    expect_write(CB_SPI_DAC, 0x08u, 0xfff0u, 2u, CB_OK);
    expect_write(CB_SPI_DAC, 0x03u, 0u, 2u, CB_OK);
    assert(cb_dac60501_write(4095u) == CB_OK);
    done();
    expect_write(CB_SPI_DAC, 0x08u, 0u, 2u, CB_TIMEOUT);
    assert(cb_dac60501_write(0u) == CB_TIMEOUT);
    assert(cb_dac60501_write(0u) == CB_NOT_CONFIGURED);
    done();
}

typedef struct {
    bool enabled, idle, wait_success;
    unsigned waits, enables;
} bridge_fake_t;
static bool bridge_init(void *context) { return context != NULL; }
static void bridge_enable(void *context, bool enabled)
{
    bridge_fake_t *fake = context;
    fake->enabled = enabled;
    ++fake->enables;
}
static bool bridge_wait(void *context, uint32_t milliseconds)
{
    bridge_fake_t *fake = context;
    assert(milliseconds == CB_BRIDGE_GUARD_MS && fake->enabled);
    ++fake->waits;
    return fake->wait_success;
}
static bool bridge_idle(void *context) { return ((bridge_fake_t *)context)->idle; }

static void test_bridge(void)
{
    bridge_fake_t fake = { .idle = true, .wait_success = true };
    cb_bridge_handle_t handle = { .context = &fake, .init = bridge_init,
        .wait_ms = bridge_wait, .set_enable = bridge_enable,
        .bus_idle = bridge_idle };
    assert(!acquire_bridge() && !release_bridge());
    assert(!init_pca9615(NULL));
    assert(init_pca9615(&handle));
    assert(!fake.enabled && !cb_bridge_is_acquired());
    assert(acquire_bridge() && fake.enabled && cb_bridge_is_acquired());
    assert(acquire_bridge() && fake.waits == 1u);
    assert(!init_pca9615(&handle));
    fake.idle = false;
    assert(!release_bridge() && fake.enabled && cb_bridge_is_acquired());
    fake.idle = true;
    assert(release_bridge() && !fake.enabled && !cb_bridge_is_acquired());
    assert(release_bridge());
    fake.wait_success = false;
    assert(!acquire_bridge() && !fake.enabled && !cb_bridge_is_acquired());
    assert(fake.waits == 2u);
}

int main(void)
{
    test_adc();
    test_dac();
    test_bridge();
    puts("device tests passed");
    return 0;
}
