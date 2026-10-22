#include "product/conductivity_hooks.h"
#include "product/protocol.h"
#include "product/settings.h"
#include "product/settings_store.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t flash_pages[2][CB_STORAGE_SLOT_BYTES];
static int program_budget;
static bool erase_fails;
static int unreadable_slot;
static bool corrupt_readback;
static unsigned erase_count;

static cb_status_t flash_read(unsigned slot, size_t offset, void *data, size_t length)
{
    assert(slot < 2u && offset + length <= CB_STORAGE_SLOT_BYTES);
    if ((int) slot == unreadable_slot) {
        return CB_IO_ERROR;
    }
    memcpy(data, flash_pages[slot] + offset, length);
    if (corrupt_readback && length == 40u) {
        ((uint8_t *) data)[12] ^= 1u;
    }
    return CB_OK;
}

static cb_status_t flash_erase(unsigned slot)
{
    assert(slot < 2u);
    ++erase_count;
    if (erase_fails) {
        /* Simulate interrupted erase: some bytes changed, the old valid page
         * must still survive in the OTHER slot. */
        memset(flash_pages[slot], 0xff, 19u);
        return CB_IO_ERROR;
    }
    memset(flash_pages[slot], 0xff, sizeof flash_pages[slot]);
    return CB_OK;
}

static cb_status_t flash_program(unsigned slot, size_t offset,
    const void *data, size_t length)
{
    const uint8_t *bytes = data;
    assert(slot < 2u && offset + length <= CB_STORAGE_SLOT_BYTES);
    assert(offset % 8u == 0u && length % 8u == 0u);
    for (size_t i = 0; i < length; ++i) {
        if (program_budget == 0) {
            return CB_IO_ERROR;
        }
        assert((flash_pages[slot][offset + i] & bytes[i]) == bytes[i]);
        flash_pages[slot][offset + i] &= bytes[i];
        if (program_budget > 0) {
            --program_budget;
        }
    }
    return CB_OK;
}

static const cb_store_io_t store_io = {
    .read = flash_read, .erase = flash_erase, .program = flash_program
};

static void reset_flash(void)
{
    memset(flash_pages, 0xff, sizeof flash_pages);
    program_budget = -1;
    erase_fails = false;
    unreadable_slot = -1;
    corrupt_readback = false;
    erase_count = 0u;
}

static uint32_t fixture_crc(const uint8_t *bytes, size_t length)
{
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= bytes[i];
        for (unsigned j = 0; j < 8u; ++j) {
            crc = (crc & 1u) ? (crc >> 1) ^ 0xedb88320u : crc >> 1;
        }
    }
    return ~crc;
}

static void fixture_generation(unsigned slot, uint32_t generation)
{
    for (unsigned i = 0; i < 4u; ++i) {
        flash_pages[slot][8u + i] = (uint8_t) (generation >> (8u * i));
    }
    uint32_t crc = fixture_crc(flash_pages[slot], 32u);
    for (unsigned i = 0; i < 4u; ++i) {
        flash_pages[slot][32u + i] = (uint8_t) (crc >> (8u * i));
    }
}

static void test_settings(void)
{
    cb_settings_t settings, decoded;
    uint8_t bytes[CB_SETTINGS_BYTES];
    cb_settings_defaults(&settings);
    assert(cb_settings_valid(&settings));
    settings.dac_code = 0x0123u;
    settings.conversion_timeout_ms = 0x0456u;
    settings.measurement_period_ms = 0x01234567u;
    settings.adc_channel = 0x8001u;
    settings.adc_config = 0x0870u;
    settings.adc_filter = 0x060180u;
    const uint8_t expected[16] = {
        0x23, 0x01, 0x56, 0x04, 0x67, 0x45, 0x23, 0x01,
        0x01, 0x80, 0x70, 0x08, 0x80, 0x01, 0x06, 0x00
    };
    cb_settings_encode(&settings, bytes);
    assert(memcmp(bytes, expected, sizeof bytes) == 0);
    assert(cb_settings_decode(bytes, sizeof bytes, &decoded) == CB_OK);
    assert(decoded.dac_code == settings.dac_code);
    assert(decoded.adc_filter == settings.adc_filter);
    assert(cb_settings_decode(bytes, sizeof bytes - 1u, &decoded) ==
        CB_INVALID_ARGUMENT);
    settings.dac_code = 4096u;
    assert(!cb_settings_valid(&settings));
    settings.dac_code = 0u;
    settings.adc_channel = 0x9001u; /* Setup 1 not configured by this example. */
    assert(!cb_settings_valid(&settings));
    settings.adc_channel = 0x8101u; /* Reserved AD7124-4 input 8. */
    assert(!cb_settings_valid(&settings));
    settings.adc_channel = 0x8001u;
    settings.adc_filter = 0x200180u; /* Reserved filter type 1. */
    assert(!cb_settings_valid(&settings));
    settings.adc_filter = 0x060180u;
    settings.conversion_timeout_ms = 2001u;
    assert(!cb_settings_valid(&settings));
    cb_settings_defaults(&settings);
#if !CB_SENSOR_PROFILE_CONFIRMED
    cb_sample_t sample = {.status = CB_OK};
    assert(cb_conductivity_prepare(&settings) == CB_NOT_CONFIGURED);
    assert(cb_conductivity_finish(&settings, &sample) == CB_NOT_CONFIGURED);
#endif
}

static void test_protocol(void)
{
    cb_command_t command;
    uint8_t frame[64] = {CB_PROTOCOL_VERSION, CB_CMD_GET_STATUS, 42u, 0u};
    assert(cb_protocol_decode(frame, 4u, &command) == CB_OK);
    assert(command.opcode == CB_CMD_GET_STATUS && command.request_id == 42u);
    assert(cb_protocol_decode(frame, 3u, &command) == CB_INVALID_ARGUMENT);
    assert(cb_protocol_decode(frame, 5u, &command) == CB_INVALID_ARGUMENT);
    frame[3] = 1u;
    assert(cb_protocol_decode(frame, 5u, &command) == CB_INVALID_ARGUMENT);
    frame[3] = 0u;
    frame[0] = 2u;
    assert(cb_protocol_decode(frame, 4u, &command) == CB_UNSUPPORTED);
    frame[0] = CB_PROTOCOL_VERSION;
    frame[1] = 0x81u;
    assert(cb_protocol_decode(frame, 4u, &command) == CB_UNSUPPORTED);
    frame[1] = CB_CMD_SET_CONFIG;
    frame[3] = CB_SETTINGS_BYTES;
    assert(cb_protocol_decode(frame, 20u, &command) == CB_OK);
    frame[3] = 28u;
    assert(cb_protocol_decode(frame, 32u, &command) == CB_INVALID_ARGUMENT);
    assert(cb_protocol_decode(frame, 33u, &command) == CB_INVALID_ARGUMENT);
    frame[1] = CB_CMD_SET_TIME;
    frame[3] = 7u;
    assert(cb_protocol_decode(frame, 11u, &command) == CB_OK);
    assert(cb_protocol_decode(NULL, 0u, &command) == CB_INVALID_ARGUMENT);

    uint8_t payload[CB_PROTOCOL_PAYLOAD_BYTES];
    memset(payload, 0xa5, sizeof payload);
    size_t length = cb_protocol_encode(CB_CMD_GET_RESULT, 7u, CB_BUSY,
        payload, sizeof payload, frame, CB_I2C_FRAME_BYTES);
    assert(length == CB_I2C_FRAME_BYTES);
    assert(frame[0] == 1u && frame[1] == 0x83u && frame[2] == 7u &&
        frame[3] == CB_BUSY && frame[4] == sizeof payload);
    assert(memcmp(frame + 5u, payload, sizeof payload) == 0);
    assert(cb_protocol_encode(1u, 0u, CB_OK, payload, sizeof payload + 1u,
        frame, sizeof frame) == 0u);
    assert(cb_protocol_encode(1u, 0u, CB_OK, NULL, 1u,
        frame, sizeof frame) == 0u);
    assert(cb_protocol_encode(1u, 0u, CB_OK, NULL, 0u, frame, 4u) == 0u);
}

static void test_store(void)
{
    cb_settings_t first, second, loaded;
    uint32_t generation;
    cb_settings_defaults(&first);
    second = first;
    second.dac_code = 37u;
    reset_flash();
    assert(cb_store_load(&store_io, &loaded, &generation) == CB_NOT_FOUND);
    assert(cb_store_save(&store_io, &first) == CB_OK);
    assert(cb_store_load(&store_io, &loaded, &generation) == CB_OK);
    assert(generation == 1u && loaded.dac_code == first.dac_code);
    uint8_t first_page[CB_STORAGE_SLOT_BYTES];
    memcpy(first_page, flash_pages[0], sizeof first_page);
    assert(cb_store_save(&store_io, &second) == CB_OK);
    assert(memcmp(first_page, flash_pages[0], sizeof first_page) == 0);
    assert(cb_store_load(&store_io, &loaded, &generation) == CB_OK);
    assert(generation == 2u && loaded.dac_code == second.dac_code);
    flash_pages[1][12] ^= 1u; /* Committed but corrupted newest record. */
    assert(cb_store_load(&store_io, &loaded, &generation) == CB_OK);
    assert(generation == 1u && loaded.dac_code == first.dac_code);

    /* Every byte boundary during body and commit programming loses power. */
    for (int cut = 0; cut < 48; ++cut) {
        reset_flash();
        memcpy(flash_pages[0], first_page, sizeof first_page);
        program_budget = cut;
        assert(cb_store_save(&store_io, &second) == CB_IO_ERROR);
        assert(cb_store_load(&store_io, &loaded, &generation) == CB_OK);
        assert(generation == 1u && loaded.dac_code == first.dac_code);
        assert(memcmp(flash_pages[0], first_page, sizeof first_page) == 0);
    }
    reset_flash();
    memcpy(flash_pages[0], first_page, sizeof first_page);
    erase_fails = true;
    assert(cb_store_save(&store_io, &second) == CB_IO_ERROR);
    assert(cb_store_load(&store_io, &loaded, &generation) == CB_OK);
    assert(generation == 1u);
    erase_fails = false;
    corrupt_readback = true;
    assert(cb_store_save(&store_io, &second) == CB_IO_ERROR);
    corrupt_readback = false;
    assert(cb_store_load(&store_io, &loaded, &generation) == CB_OK);
    assert(generation == 1u);

    /* A hard read error is not evidence that the other page may be erased. */
    unreadable_slot = 1;
    unsigned old_erase_count = erase_count;
    assert(cb_store_load(&store_io, &loaded, &generation) == CB_IO_ERROR);
    assert(cb_store_save(&store_io, &second) == CB_IO_ERROR);
    assert(erase_count == old_erase_count);
    unreadable_slot = -1;

    /* Serial generation ordering remains correct across wraparound. */
    reset_flash();
    memcpy(flash_pages[0], first_page, sizeof first_page);
    fixture_generation(0u, UINT32_MAX);
    assert(cb_store_save(&store_io, &second) == CB_OK);
    assert(cb_store_load(&store_io, &loaded, &generation) == CB_OK);
    assert(generation == 0u && loaded.dac_code == second.dac_code);
    fixture_generation(1u, 0x7fffffffu); /* Exactly half a sequence space apart. */
    old_erase_count = erase_count;
    assert(cb_store_load(&store_io, &loaded, &generation) == CB_CORRUPT);
    assert(cb_store_save(&store_io, &second) == CB_CORRUPT);
    assert(erase_count == old_erase_count);
}

int main(void)
{
    test_settings();
    test_protocol();
    test_store();
    puts("Product tests passed");
    return 0;
}
