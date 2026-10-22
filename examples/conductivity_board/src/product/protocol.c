#include "product/protocol.h"
#include "product/settings.h"

#include <string.h>

_Static_assert(CB_PROTOCOL_PAYLOAD_BYTES >= CB_SETTINGS_BYTES &&
    CB_PROTOCOL_PAYLOAD_BYTES <= UINT8_MAX,
    "Protocol frames must fit settings and an 8-bit payload length");

static cb_status_t command_payload_length(uint8_t opcode, size_t *length)
{
    switch (opcode) {
    case CB_CMD_SET_CONFIG:
        *length = CB_SETTINGS_BYTES;
        return CB_OK;
    case CB_CMD_SET_TIME:
        /* Little-endian year16, month, day, hour, minute, second. */
        *length = 7u;
        return CB_OK;
    case CB_CMD_GET_STATUS:
    case CB_CMD_START_MEASUREMENT:
    case CB_CMD_GET_RESULT:
    case CB_CMD_GET_CONFIG:
    case CB_CMD_SAVE_CONFIG:
    case CB_CMD_GET_TIME:
    case CB_CMD_END_SESSION:
        *length = 0u;
        return CB_OK;
    default:
        return CB_UNSUPPORTED;
    }
}

cb_status_t cb_protocol_decode(const uint8_t *frame, size_t length,
    cb_command_t *command)
{
    size_t expected_length;
    cb_command_t decoded = {0};
    cb_status_t status;

    if (frame == NULL || command == NULL ||
        length < CB_COMMAND_HEADER_BYTES || length > CB_I2C_FRAME_BYTES) {
        return CB_INVALID_ARGUMENT;
    }
    if (frame[0] != CB_PROTOCOL_VERSION) {
        return CB_UNSUPPORTED;
    }
    if (frame[3] > CB_PROTOCOL_PAYLOAD_BYTES ||
        length != CB_COMMAND_HEADER_BYTES + (size_t) frame[3]) {
        return CB_INVALID_ARGUMENT;
    }
    status = command_payload_length(frame[1], &expected_length);
    if (status != CB_OK) {
        return status;
    }
    if (expected_length != frame[3]) {
        return CB_INVALID_ARGUMENT;
    }

    decoded.opcode = frame[1];
    decoded.request_id = frame[2];
    decoded.payload_length = frame[3];
    memcpy(decoded.payload, frame + CB_COMMAND_HEADER_BYTES, frame[3]);
    *command = decoded;
    return CB_OK;
}

size_t cb_protocol_encode(uint8_t opcode, uint8_t request_id, cb_status_t status,
    const uint8_t *payload, size_t payload_length, uint8_t *frame, size_t capacity)
{
    size_t length = CB_RESPONSE_HEADER_BYTES + payload_length;

    if (frame == NULL || opcode > 0x7fu ||
        (unsigned) status > CB_UNSUPPORTED ||
        payload_length > CB_PROTOCOL_PAYLOAD_BYTES || capacity < length ||
        (payload_length != 0u && payload == NULL)) {
        return 0u;
    }
    frame[0] = CB_PROTOCOL_VERSION;
    frame[1] = (uint8_t) (opcode | 0x80u);
    frame[2] = request_id;
    frame[3] = (uint8_t) status;
    frame[4] = (uint8_t) payload_length;
    if (payload_length != 0u) {
        memcpy(frame + CB_RESPONSE_HEADER_BYTES, payload, payload_length);
    }
    return length;
}
