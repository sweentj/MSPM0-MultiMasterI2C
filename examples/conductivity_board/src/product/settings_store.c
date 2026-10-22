#include "product/settings_store.h"
#include "product/settings.h"

#include <string.h>

/* Two independent erase pages. Each contains one explicitly serialized record:
 *  0 magic "CBST"       4 schema16=1        6 payload_bytes16=16
 *  8 generation32      12 settings[16]     28 reserved32=0
 * 32 CRC32             36 reserved32=0    40 commit[8]="COMMIT01"
 * Integers are little endian. CRC-32/ISO-HDLC covers bytes 0..31. Body and commit
 * are separate, 8-byte-aligned flash writes; no word is programmed twice.
 * The old valid page is preserved until the following save needs its slot. */
#define RECORD_BODY_BYTES (40u)
#define RECORD_BYTES (48u)
#define RECORD_CRC_OFFSET (32u)

_Static_assert(CB_STORAGE_SLOT_BYTES >= RECORD_BYTES,
    "A storage slot must contain one complete journal record");

static const uint8_t record_magic[4] = {'C', 'B', 'S', 'T'};
static const uint8_t commit_marker[8] = {'C', 'O', 'M', 'M', 'I', 'T', '0', '1'};

typedef struct {
    cb_status_t status;
    uint32_t generation;
    cb_settings_t settings;
    uint8_t bytes[RECORD_BYTES];
} record_t;

static uint32_t get32(const uint8_t *bytes)
{
    return (uint32_t) bytes[0] | ((uint32_t) bytes[1] << 8) |
        ((uint32_t) bytes[2] << 16) | ((uint32_t) bytes[3] << 24);
}

static void put32(uint8_t *bytes, uint32_t value)
{
    for (unsigned i = 0; i < 4u; ++i) {
        bytes[i] = (uint8_t) (value >> (i * 8u));
    }
}

static uint32_t crc32(const uint8_t *bytes, size_t length)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < length; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8u; ++bit) {
            uint32_t low_bit_mask = 0u - (crc & 1u);
            crc = (crc >> 1) ^ (0xedb88320u & low_bit_mask);
        }
    }
    return ~crc;
}

static bool io_valid(const cb_store_io_t *io, bool writing)
{
    return io != NULL && io->read != NULL &&
        (!writing || (io->erase != NULL && io->program != NULL));
}

static void read_record(const cb_store_io_t *io, unsigned slot,
    record_t *record)
{
    record->status = io->read(slot, 0u, record->bytes, RECORD_BYTES);
    if (record->status != CB_OK) {
        return;
    }
    bool all_erased = true;
    for (size_t i = 0; i < RECORD_BYTES; ++i) {
        if (record->bytes[i] != 0xffu) {
            all_erased = false;
            break;
        }
    }
    if (all_erased) {
        record->status = CB_NOT_FOUND;
        return;
    }
    const uint8_t *bytes = record->bytes;
    if (memcmp(bytes, record_magic, sizeof record_magic) != 0 ||
        bytes[4] != 1u || bytes[5] != 0u ||
        bytes[6] != CB_SETTINGS_BYTES || bytes[7] != 0u ||
        get32(bytes + 28u) != 0u || get32(bytes + 36u) != 0u ||
        get32(bytes + RECORD_CRC_OFFSET) != crc32(bytes, RECORD_CRC_OFFSET) ||
        memcmp(bytes + RECORD_BODY_BYTES, commit_marker,
            sizeof commit_marker) != 0 ||
        cb_settings_decode(bytes + 12u, CB_SETTINGS_BYTES,
            &record->settings) != CB_OK) {
        record->status = CB_CORRUPT;
        return;
    }
    record->generation = get32(bytes + 8u);
}

static bool hard_read_error(cb_status_t status)
{
    return status != CB_OK && status != CB_NOT_FOUND && status != CB_CORRUPT;
}

/* Modulo generation ordering handles UINT32_MAX -> 0. A half-range difference
 * or equal generations with different contents is ambiguous and fails closed. */
static cb_status_t newest_record(const record_t records[2], unsigned *newest)
{
    for (unsigned i = 0; i < 2u; ++i) {
        if (hard_read_error(records[i].status)) {
            return records[i].status;
        }
    }
    if (records[0].status != CB_OK && records[1].status != CB_OK) {
        return records[0].status == CB_CORRUPT ||
            records[1].status == CB_CORRUPT ? CB_CORRUPT : CB_NOT_FOUND;
    }
    if (records[0].status != CB_OK) {
        *newest = 1u;
    } else if (records[1].status != CB_OK) {
        *newest = 0u;
    } else {
        uint32_t difference = records[1].generation - records[0].generation;
        if (difference == 0x80000000u ||
            (difference == 0u && memcmp(records[0].bytes,
                records[1].bytes, RECORD_BODY_BYTES) != 0)) {
            return CB_CORRUPT;
        }
        *newest = difference != 0u && difference < 0x80000000u ? 1u : 0u;
    }
    return CB_OK;
}

cb_status_t cb_store_load(const cb_store_io_t *io, cb_settings_t *settings,
    uint32_t *generation)
{
    record_t records[2];
    unsigned newest;
    cb_status_t status;

    if (!io_valid(io, false) || settings == NULL || generation == NULL) {
        return CB_INVALID_ARGUMENT;
    }
    read_record(io, 0u, &records[0]);
    read_record(io, 1u, &records[1]);
    status = newest_record(records, &newest);
    if (status == CB_OK) {
        *settings = records[newest].settings;
        *generation = records[newest].generation;
    }
    return status;
}

cb_status_t cb_store_save(const cb_store_io_t *io,
    const cb_settings_t *settings)
{
    record_t records[2];
    record_t verified;
    unsigned newest = 0u;
    unsigned target = 0u;
    uint32_t generation = 1u;
    uint8_t body[RECORD_BODY_BYTES] = {0};
    uint8_t readback[RECORD_BODY_BYTES];
    cb_status_t status;

    if (!io_valid(io, true) || !cb_settings_valid(settings)) {
        return CB_INVALID_ARGUMENT;
    }
    read_record(io, 0u, &records[0]);
    read_record(io, 1u, &records[1]);
    status = newest_record(records, &newest);
    if (status == CB_OK) {
        target = newest ^ 1u;
        generation = records[newest].generation + 1u;
    } else if (status != CB_NOT_FOUND && status != CB_CORRUPT) {
        return status;
    } else if (records[0].status == CB_OK || records[1].status == CB_OK) {
        /* Two valid but inconsistently ordered records: never erase either. */
        return CB_CORRUPT;
    }

    memcpy(body, record_magic, sizeof record_magic);
    body[4] = 1u;
    body[6] = CB_SETTINGS_BYTES;
    put32(body + 8u, generation);
    cb_settings_encode(settings, body + 12u);
    put32(body + RECORD_CRC_OFFSET, crc32(body, RECORD_CRC_OFFSET));

    status = io->erase(target);
    if (status != CB_OK) {
        return status;
    }
    status = io->program(target, 0u, body, sizeof body);
    if (status != CB_OK) {
        return status;
    }
    status = io->read(target, 0u, readback, sizeof readback);
    if (status != CB_OK || memcmp(body, readback, sizeof body) != 0) {
        return status == CB_OK ? CB_IO_ERROR : status;
    }
    /* Only a completely written, verified body may be committed. */
    status = io->program(target, RECORD_BODY_BYTES,
        commit_marker, sizeof commit_marker);
    if (status != CB_OK) {
        return status;
    }
    read_record(io, target, &verified);
    if (verified.status != CB_OK) {
        return verified.status;
    }
    return memcmp(verified.bytes, body, sizeof body) == 0 ? CB_OK : CB_IO_ERROR;
}
