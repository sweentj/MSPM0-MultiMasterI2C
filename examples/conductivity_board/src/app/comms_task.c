#include "app/app_internal.h"
#include "product/protocol.h"
#include "product/settings.h"
#include "wrapper/hal/board_hal.h"
#include "wrapper/hal/i2c_target.h"
#include "wrapper/hal/pca9615.h"

#include <string.h>

typedef struct {
    cb_settings_t settings;       /* Only this task modifies current settings. */
    cb_measure_result_t result;
    cb_status_t save_status;
    uint8_t save_request_id;
    bool ready;
    bool measuring;
    bool saving;
    bool result_exists;
    bool online;
    TickType_t session_started;
    TickType_t last_periodic_start;
} comms_state_t;

static void put32(uint8_t *bytes, uint32_t value)
{
    for (unsigned i = 0; i < 4u; ++i) {
        bytes[i] = (uint8_t) (value >> (8u * i));
    }
}

static void respond(uint8_t opcode, uint8_t request_id, cb_status_t status,
    const uint8_t *payload, size_t length)
{
    uint8_t frame[CB_I2C_FRAME_BYTES];
    size_t frame_length = cb_protocol_encode(opcode, request_id, status,
        payload, length, frame, sizeof(frame));

    configASSERT(frame_length != 0u);
    cb_i2c_target_publish(frame, frame_length);
}

static void respond_status(const comms_state_t *state, uint8_t request_id)
{
    uint8_t payload[10] = {0};

    payload[0] = (uint8_t) ((state->ready ? 1u : 0u) |
        (state->measuring ? 2u : 0u) | (state->saving ? 4u : 0u) |
        (state->result_exists ? 8u : 0u));
    payload[1] = state->result.request_id;
    payload[2] = (uint8_t) state->result.sample.status;
    payload[3] = state->save_request_id;
    payload[4] = (uint8_t) state->save_status;
    payload[5] = CB_USE_SENSOR_STUBS ? 1u : 0u;
    put32(payload + 6u, cb_board_reset_cause());
    respond(CB_CMD_GET_STATUS, request_id, state->ready ? CB_OK : CB_BUSY,
        payload, sizeof(payload));
}

static cb_status_t request_measurement(comms_state_t *state, uint8_t request_id)
{
    cb_measure_request_t request = {
        .request_id = request_id,
        .settings = state->settings
    };

    if (state->measuring) {
        return CB_BUSY;
    }
    if (xQueueSend(cb_measure_requests, &request, 0u) != pdPASS) {
        return CB_QUEUE_FULL;
    }
    state->measuring = true;
    state->result_exists = false;
    state->result = (cb_measure_result_t) {
        .request_id = request_id,
        .sample = {.status = CB_BUSY}
    };
    state->last_periodic_start = xTaskGetTickCount();
    return CB_BUSY;
}

static void accept_results(comms_state_t *state)
{
    cb_measure_result_t sample;
    cb_memory_result_t memory;

    if (xQueueReceive(cb_measure_results, &sample, 0u) == pdPASS) {
        state->result = sample;
        state->measuring = false;
        state->result_exists = true;
    }
    if (xQueueReceive(cb_memory_results, &memory, 0u) == pdPASS) {
        if (memory.startup_load) {
            if (memory.status == CB_OK) {
                state->settings = memory.settings;
            }
            /* Missing/corrupt storage leaves the validated defaults intact. */
            state->ready = true;
            state->last_periodic_start = xTaskGetTickCount();
        } else {
            state->save_request_id = memory.request_id;
            state->saving = false;
        }
        state->save_status = memory.status;
    }
    /* Results update retained state, never an unrelated host response. */
}

static void handle_command(comms_state_t *state, const cb_host_frame_t *frame)
{
    cb_command_t command;
    cb_status_t status = cb_protocol_decode(frame->bytes, frame->length,
        &command);
    uint8_t payload[CB_PROTOCOL_PAYLOAD_BYTES];

    if (status != CB_OK) {
        uint8_t opcode = frame->length > 1u ? frame->bytes[1] & 0x7fu : 0u;
        uint8_t id = frame->length > 2u ? frame->bytes[2] : 0u;
        respond(opcode, id, status, NULL, 0u);
        return;
    }
    if (command.opcode == CB_CMD_GET_STATUS) {
        respond_status(state, command.request_id);
        return;
    }
    if (!state->ready) {
        respond(command.opcode, command.request_id, CB_BUSY, NULL, 0u);
        return;
    }

    switch (command.opcode) {
    case CB_CMD_START_MEASUREMENT:
        status = request_measurement(state, command.request_id);
        /* BUSY plus this ID identifies the accepted/current measurement. */
        payload[0] = state->result.request_id;
        respond(command.opcode, command.request_id, status, payload, 1u);
        break;
    case CB_CMD_GET_RESULT:
        if (state->measuring) {
            payload[0] = state->result.request_id;
            respond(command.opcode, command.request_id, CB_BUSY, payload, 1u);
        } else if (!state->result_exists) {
            respond(command.opcode, command.request_id, CB_NOT_FOUND, NULL, 0u);
        } else {
            payload[0] = state->result.request_id;
            put32(payload + 1u, state->result.sample.raw_adc);
            put32(payload + 5u, state->result.sample.sample_number);
            respond(command.opcode, command.request_id,
                state->result.sample.status, payload, 9u);
        }
        break;
    case CB_CMD_GET_CONFIG:
        cb_settings_encode(&state->settings, payload);
        respond(command.opcode, command.request_id, CB_OK, payload,
            CB_SETTINGS_BYTES);
        break;
    case CB_CMD_SET_CONFIG: {
        cb_settings_t settings;
        status = cb_settings_decode(command.payload, command.payload_length,
            &settings);
        if (status == CB_OK) {
            state->settings = settings;
            state->last_periodic_start = xTaskGetTickCount();
        }
        respond(command.opcode, command.request_id, status, NULL, 0u);
        break;
    }
    case CB_CMD_SAVE_CONFIG: {
        cb_memory_request_t request = {
            .request_id = command.request_id,
            .settings = state->settings
        };
        if (state->saving) {
            status = CB_BUSY;
        } else if (xQueueSend(cb_memory_requests, &request, 0u) != pdPASS) {
            status = CB_QUEUE_FULL;
        } else {
            state->saving = true;
            state->save_request_id = command.request_id;
            state->save_status = CB_BUSY;
            status = CB_BUSY;
        }
        payload[0] = state->save_request_id;
        respond(command.opcode, command.request_id, status, payload, 1u);
        break;
    }
    case CB_CMD_GET_TIME: {
        cb_datetime_t time = {0};
        status = cb_rtc_get(&time);
        payload[0] = (uint8_t) time.year;
        payload[1] = (uint8_t) (time.year >> 8);
        payload[2] = time.month;
        payload[3] = time.day;
        payload[4] = time.hour;
        payload[5] = time.minute;
        payload[6] = time.second;
        payload[7] = time.valid ? 1u : 0u;
        respond(command.opcode, command.request_id, status, payload, 8u);
        break;
    }
    case CB_CMD_SET_TIME: {
        cb_datetime_t time = {
            .year = (uint16_t) ((uint16_t) command.payload[0] |
                (uint16_t) ((uint16_t) command.payload[1] << 8)),
            .month = command.payload[2],
            .day = command.payload[3],
            .hour = command.payload[4],
            .minute = command.payload[5],
            .second = command.payload[6],
            .valid = true
        };
        respond(command.opcode, command.request_id, cb_rtc_set(&time), NULL, 0u);
        break;
    }
    case CB_CMD_END_SESSION:
        /* Keep the bridge up through the quiet guard, allowing this ACK to be
         * read. Accepted work and its results are retained until complete. */
        respond(command.opcode, command.request_id, CB_OK, NULL, 0u);
        break;
    default:
        respond(command.opcode, command.request_id, CB_UNSUPPORTED, NULL, 0u);
        break;
    }
}

static bool queues_empty(void)
{
    return uxQueueMessagesWaiting(cb_host_commands) == 0u &&
        uxQueueMessagesWaiting(cb_measure_results) == 0u &&
        uxQueueMessagesWaiting(cb_memory_results) == 0u;
}

static void release_if_idle(comms_state_t *state)
{
    TickType_t now = xTaskGetTickCount();
    TickType_t idle_ticks = pdMS_TO_TICKS(CB_COMMS_SESSION_MS);
    TickType_t activity = (TickType_t) cb_i2c_target_last_activity();

    if (!state->online || !state->ready || state->measuring || state->saving ||
        (TickType_t) (now - state->session_started) < idle_ticks ||
        (TickType_t) (now - activity) < idle_ticks) {
        return;
    }

    /* release_bridge() is immediate: it only checks idle and changes EN.
     * Keep this final queue check and gating atomic against the receive ISR. */
    taskENTER_CRITICAL();
    if (queues_empty() && cb_i2c_target_is_idle()) {
        cb_i2c_target_set_online(false);
        if (release_bridge()) {
            state->online = false;
        } else {
            cb_i2c_target_set_online(true);
        }
    }
    taskEXIT_CRITICAL();
}

void cb_comms_task(void *argument)
{
    comms_state_t state = {
        .result = {.sample = {.status = CB_NOT_FOUND}},
        .save_status = CB_BUSY
    };
    bool bridge_initialized;
    uint32_t events = CB_COMMS_WAKE;
    (void) argument;

    cb_settings_defaults(&state.settings);
    cb_i2c_target_init();
    bridge_initialized = init_pca9615(cb_board_bridge_handle());
    respond_status(&state, 0u);
    cb_board_start_irqs();

    for (;;) {
        cb_host_frame_t frame;

        cb_app_heartbeat(CB_HEALTH_COMMS);
        if ((events & CB_COMMS_WAKE) != 0u) {
            if (!bridge_initialized) {
                bridge_initialized = init_pca9615(cb_board_bridge_handle());
            }
            if (bridge_initialized && acquire_bridge()) {
                cb_i2c_target_set_online(true);
                state.online = true;
                state.session_started = xTaskGetTickCount();
            }
        }

        accept_results(&state);
        if (xQueueReceive(cb_host_commands, &frame, 0u) == pdPASS) {
            handle_command(&state, &frame);
        }
        if (state.ready && !state.measuring &&
            state.settings.measurement_period_ms != 0u &&
            (TickType_t) (xTaskGetTickCount() - state.last_periodic_start) >=
                pdMS_TO_TICKS(state.settings.measurement_period_ms)) {
            /* Periodic requests use ID zero and never build up a backlog. */
            (void) request_measurement(&state, 0u);
        }
        release_if_idle(&state);

        events = 0u;
        (void) xTaskNotifyWait(0u, UINT32_MAX, &events,
            queues_empty() ? cb_health_wait() : 0u);
    }
}

bool cb_comms_receive_from_isr(const uint8_t *frame, size_t length)
{
    cb_host_frame_t command;
    BaseType_t woken = pdFALSE;

    if (frame == NULL || length == 0u || length > sizeof(command.bytes) ||
        cb_host_commands == NULL || cb_comms_task_handle == NULL) {
        return false;
    }
    command.length = length;
    memcpy(command.bytes, frame, length);
    if (xQueueSendFromISR(cb_host_commands, &command, &woken) != pdPASS) {
        return false;
    }
    (void) xTaskNotifyFromISR(cb_comms_task_handle, CB_COMMS_WORK, eSetBits,
        &woken);
    portYIELD_FROM_ISR(woken);
    return true;
}

void comms_wake_from_isr(void)
{
    BaseType_t woken = pdFALSE;

    if (cb_comms_task_handle != NULL) {
        (void) xTaskNotifyFromISR(cb_comms_task_handle, CB_COMMS_WAKE, eSetBits,
            &woken);
        portYIELD_FROM_ISR(woken);
    }
}
