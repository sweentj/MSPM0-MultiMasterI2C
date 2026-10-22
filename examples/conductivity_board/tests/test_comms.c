#include <stdio.h>
#include <string.h>

/* Include the task to test its small sequential command handlers directly.
 * The fake queues provide copies just like FreeRTOS, without a host scheduler. */
#include "app/comms_task.c"

static unsigned critical_depth;
static TestQueue command_queue = {.item_size = sizeof(cb_host_frame_t)};
static TestQueue measure_request_queue = {.item_size = sizeof(cb_measure_request_t)};
static TestQueue measure_result_queue = {.item_size = sizeof(cb_measure_result_t)};
static TestQueue memory_request_queue = {.item_size = sizeof(cb_memory_request_t)};
static TestQueue memory_result_queue = {.item_size = sizeof(cb_memory_result_t)};
QueueHandle_t cb_host_commands = &command_queue;
QueueHandle_t cb_measure_requests = &measure_request_queue;
QueueHandle_t cb_measure_results = &measure_result_queue;
QueueHandle_t cb_memory_requests = &memory_request_queue;
QueueHandle_t cb_memory_results = &memory_result_queue;
QueueHandle_t cb_sense_requests, cb_sense_results;
TaskHandle_t cb_comms_task_handle = (void *) 1;
static TickType_t ticks, activity;
static uint8_t response[CB_I2C_FRAME_BYTES];
static size_t response_length;
static unsigned releases;
static bool online;

void cb_test_enter_critical(void) { ++critical_depth; }
void cb_test_exit_critical(void)
{
    assert(critical_depth != 0u);
    --critical_depth;
}
BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout)
{
    (void) timeout;
    if (queue->count) return pdFALSE;
    assert(queue->item_size <= sizeof(queue->data));
    memcpy(queue->data, item, queue->item_size);
    queue->count = 1;
    return pdPASS;
}
BaseType_t xQueueSendFromISR(QueueHandle_t queue, const void *item, BaseType_t *woken)
{ (void) woken; return xQueueSend(queue, item, 0); }
BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t timeout)
{
    (void) timeout;
    if (!queue->count) return pdFALSE;
    memcpy(item, queue->data, queue->item_size);
    queue->count = 0;
    return pdPASS;
}
UBaseType_t uxQueueMessagesWaiting(QueueHandle_t queue) { return queue->count; }
TickType_t xTaskGetTickCount(void) { return ticks; }
BaseType_t xTaskNotifyWait(uint32_t a, uint32_t b, uint32_t *c, TickType_t d)
{ (void) a; (void) b; (void) c; (void) d; return pdFALSE; }
BaseType_t xTaskNotifyFromISR(TaskHandle_t a, uint32_t b, eNotifyAction c, BaseType_t *d)
{ (void) a; (void) b; (void) c; (void) d; return pdPASS; }
void cb_app_heartbeat(cb_health_task_t task) { (void) task; }
TickType_t cb_health_wait(void) { return 250; }
void cb_i2c_target_publish(const uint8_t *frame, size_t length)
{ memcpy(response, frame, length); response_length = length; }
void cb_i2c_target_init(void) {}
void cb_i2c_target_set_online(bool value) { online = value; }
bool cb_i2c_target_is_idle(void) { return true; }
uint32_t cb_i2c_target_last_activity(void) { return activity; }
uint32_t cb_board_reset_cause(void) { return 0x12345678; }
void cb_board_start_irqs(void) {}
cb_bridge_handle_t *cb_board_bridge_handle(void) { return NULL; }
bool init_pca9615(void *handle) { (void) handle; return true; }
bool acquire_bridge(void) { return true; }
bool release_bridge(void)
{ assert(critical_depth); ++releases; return true; }
cb_status_t cb_rtc_get(cb_datetime_t *time) { (void) time; return CB_NOT_CONFIGURED; }
cb_status_t cb_rtc_set(const cb_datetime_t *time) { (void) time; return CB_OK; }

static void command(comms_state_t *state, uint8_t opcode, uint8_t id,
    const uint8_t *payload, size_t length)
{
    cb_host_frame_t frame = {.length = 4 + length};
    frame.bytes[0] = CB_PROTOCOL_VERSION;
    frame.bytes[1] = opcode;
    frame.bytes[2] = id;
    frame.bytes[3] = (uint8_t) length;
    if (length) memcpy(frame.bytes + 4, payload, length);
    handle_command(state, &frame);
    assert(response_length >= 5 && response[1] == (opcode | 0x80) &&
        response[2] == id);
}

static void test_startup_and_measurement(comms_state_t *state)
{
    cb_settings_defaults(&state->settings);
    command(state, CB_CMD_GET_STATUS, 1, NULL, 0);
    assert(response[3] == CB_BUSY && response[4] == 10);
    command(state, CB_CMD_GET_CONFIG, 2, NULL, 0);
    assert(response[3] == CB_BUSY);

    cb_memory_result_t startup = {.startup_load = true, .status = CB_CORRUPT};
    assert(xQueueSend(cb_memory_results, &startup, 0));
    accept_results(state);
    assert(state->ready && state->save_status == CB_CORRUPT);
    command(state, CB_CMD_START_MEASUREMENT, 10, NULL, 0);
    assert(response[3] == CB_BUSY && response[5] == 10);
    command(state, CB_CMD_START_MEASUREMENT, 11, NULL, 0);
    assert(response[3] == CB_BUSY && response[5] == 10);

    cb_settings_t settings = state->settings;
    settings.dac_code = 321;
    uint8_t bytes[CB_SETTINGS_BYTES];
    cb_settings_encode(&settings, bytes);
    command(state, CB_CMD_SET_CONFIG, 12, bytes, sizeof(bytes));
    assert(response[3] == CB_OK && state->settings.dac_code == 321);
    cb_measure_request_t measurement;
    assert(xQueueReceive(cb_measure_requests, &measurement, 0));
    assert(measurement.request_id == 10 && measurement.settings.dac_code == 0);

    cb_measure_result_t result = {.request_id = 10,
        .sample = {.raw_adc = 0xabcdef, .sample_number = 7, .status = CB_OK}};
    assert(xQueueSend(cb_measure_results, &result, 0));
    uint8_t previous_response[sizeof(response)];
    memcpy(previous_response, response, sizeof(response));
    accept_results(state);
    assert(memcmp(previous_response, response, sizeof(response)) == 0);
    command(state, CB_CMD_GET_RESULT, 99, NULL, 0);
    assert(response[3] == CB_OK && response[4] == 9 && response[5] == 10 &&
        response[6] == 0xef && response[7] == 0xcd && response[8] == 0xab &&
        response[10] == 7);
}

static void test_save_ownership_and_errors(comms_state_t *state)
{
    command(state, CB_CMD_SAVE_CONFIG, 20, NULL, 0);
    assert(response[3] == CB_BUSY && response[5] == 20);
    command(state, CB_CMD_SAVE_CONFIG, 21, NULL, 0);
    assert(response[3] == CB_BUSY && response[5] == 20);
    cb_memory_request_t save;
    assert(xQueueReceive(cb_memory_requests, &save, 0));
    assert(save.settings.dac_code == 321 && save.request_id == 20);

    cb_settings_t settings = state->settings;
    settings.dac_code = 123;
    uint8_t bytes[CB_SETTINGS_BYTES];
    cb_settings_encode(&settings, bytes);
    command(state, CB_CMD_SET_CONFIG, 22, bytes, sizeof(bytes));
    cb_memory_result_t saved = {.request_id = 20, .status = CB_IO_ERROR,
        .settings = save.settings};
    assert(xQueueSend(cb_memory_results, &saved, 0));
    accept_results(state);
    assert(!state->saving && state->save_status == CB_IO_ERROR &&
        state->settings.dac_code == 123);
}

static void test_idle_gating(comms_state_t *state)
{
    state->online = online = true;
    state->session_started = 0;
    ticks = 3000;
    activity = 2500;
    command(state, CB_CMD_END_SESSION, 30, NULL, 0);
    assert(response[3] == CB_OK && releases == 0);
    release_if_idle(state);
    assert(state->online && releases == 0);
    activity = 0;
    command_queue.count = 1;
    release_if_idle(state);
    assert(state->online && releases == 0);
    command_queue.count = 0;
    state->measuring = true;
    release_if_idle(state);
    assert(state->online && releases == 0);
    state->measuring = false;
    release_if_idle(state);
    assert(!state->online && !online && releases == 1 && !critical_depth);
}

static void test_isr_queue_bounds(void)
{
    uint8_t frame[] = {1, CB_CMD_GET_STATUS, 44, 0};
    assert(cb_comms_receive_from_isr(frame, sizeof(frame)));
    assert(!cb_comms_receive_from_isr(frame, sizeof(frame)));
    assert(command_queue.count == 1);
    assert(!cb_comms_receive_from_isr(NULL, sizeof(frame)));
    assert(!cb_comms_receive_from_isr(frame, CB_I2C_FRAME_BYTES + 1));
}

int main(void)
{
    comms_state_t state = {.save_status = CB_BUSY};
    test_startup_and_measurement(&state);
    test_save_ownership_and_errors(&state);
    test_idle_gating(&state);
    test_isr_queue_bounds();
    puts("Comms request ownership, result polling, queue bounds and idle gating passed.");
    return 0;
}
