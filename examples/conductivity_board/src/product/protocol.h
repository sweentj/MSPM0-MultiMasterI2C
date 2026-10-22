#ifndef CB_PROTOCOL_H
#define CB_PROTOCOL_H

#include "product/common.h"
#include "config/project_config.h"

#define CB_PROTOCOL_VERSION (1u)
#define CB_COMMAND_HEADER_BYTES (4u)
#define CB_RESPONSE_HEADER_BYTES (5u)
#define CB_PROTOCOL_PAYLOAD_BYTES (CB_I2C_FRAME_BYTES - CB_RESPONSE_HEADER_BYTES)

typedef enum {
    CB_CMD_GET_STATUS = 1,
    CB_CMD_START_MEASUREMENT = 2,
    CB_CMD_GET_RESULT = 3,
    CB_CMD_GET_CONFIG = 4,
    CB_CMD_SET_CONFIG = 5,
    CB_CMD_SAVE_CONFIG = 6,
    CB_CMD_GET_TIME = 7,
    CB_CMD_SET_TIME = 8,
    CB_CMD_END_SESSION = 9
} cb_opcode_t;

typedef struct {
    uint8_t opcode, request_id, payload_length;
    uint8_t payload[CB_PROTOCOL_PAYLOAD_BYTES];
} cb_command_t;

/* Commands: [version, opcode, request_id, payload_length, payload...].
 * Responses: [version, opcode|0x80, request_id, status, length, payload...]. */
cb_status_t cb_protocol_decode(const uint8_t *frame, size_t length,
    cb_command_t *command);
size_t cb_protocol_encode(uint8_t opcode, uint8_t request_id, cb_status_t status,
    const uint8_t *payload, size_t payload_length, uint8_t *frame, size_t capacity);

#endif
