#include "app/app_internal.h"

QueueHandle_t cb_measure_requests;
QueueHandle_t cb_measure_results;
QueueHandle_t cb_sense_requests;
QueueHandle_t cb_sense_results;
QueueHandle_t cb_memory_requests;
QueueHandle_t cb_memory_results;
QueueHandle_t cb_host_commands;
TaskHandle_t cb_comms_task_handle;

static StaticQueue_t measure_request_control, measure_result_control;
static StaticQueue_t sense_request_control, sense_result_control;
static StaticQueue_t memory_request_control, memory_result_control;
static StaticQueue_t command_control;
static uint8_t measure_request_bytes[sizeof(cb_measure_request_t)];
static uint8_t measure_result_bytes[sizeof(cb_measure_result_t)];
static uint8_t sense_request_bytes[sizeof(cb_measure_request_t)];
static uint8_t sense_result_bytes[sizeof(cb_measure_result_t)];
static uint8_t memory_request_bytes[sizeof(cb_memory_request_t)];
static uint8_t memory_result_bytes[sizeof(cb_memory_result_t)];
static uint8_t command_bytes[CB_COMMAND_QUEUE_LENGTH * sizeof(cb_host_frame_t)];

static StaticTask_t conductivity_control, sensing_control, comms_control;
static StaticTask_t memory_control, watchdog_control;
static StackType_t conductivity_stack[CB_TASK_STACK_WORDS];
static StackType_t sensing_stack[CB_TASK_STACK_WORDS];
static StackType_t comms_stack[CB_TASK_STACK_WORDS];
static StackType_t memory_stack[CB_TASK_STACK_WORDS];
static StackType_t watchdog_stack[CB_WATCHDOG_STACK_WORDS];
static volatile TickType_t heartbeat[CB_HEALTH_TASK_COUNT];

TickType_t cb_health_wait(void)
{
    return pdMS_TO_TICKS(CB_HEALTH_INTERVAL_MS);
}

void cb_app_heartbeat(cb_health_task_t task)
{
    configASSERT(task < CB_HEALTH_TASK_COUNT);
    heartbeat[task] = xTaskGetTickCount();
}

bool cb_app_tasks_healthy(void)
{
    TickType_t now = xTaskGetTickCount();
    TickType_t deadline = pdMS_TO_TICKS(CB_HEALTH_DEADLINE_MS);

    for (unsigned i = 0; i < CB_HEALTH_TASK_COUNT; ++i) {
        if ((TickType_t) (now - heartbeat[i]) > deadline) {
            return false;
        }
    }
    return true;
}

void cb_comms_notify(void)
{
    (void) xTaskNotify(cb_comms_task_handle, CB_COMMS_WORK, eSetBits);
}

bool cb_app_init(void)
{
    /* Every queue and task handle exists before the scheduler enables IRQs. */
    cb_measure_requests = xQueueCreateStatic(1u, sizeof(cb_measure_request_t),
        measure_request_bytes, &measure_request_control);
    cb_measure_results = xQueueCreateStatic(1u, sizeof(cb_measure_result_t),
        measure_result_bytes, &measure_result_control);
    cb_sense_requests = xQueueCreateStatic(1u, sizeof(cb_measure_request_t),
        sense_request_bytes, &sense_request_control);
    cb_sense_results = xQueueCreateStatic(1u, sizeof(cb_measure_result_t),
        sense_result_bytes, &sense_result_control);
    cb_memory_requests = xQueueCreateStatic(1u, sizeof(cb_memory_request_t),
        memory_request_bytes, &memory_request_control);
    cb_memory_results = xQueueCreateStatic(1u, sizeof(cb_memory_result_t),
        memory_result_bytes, &memory_result_control);
    cb_host_commands = xQueueCreateStatic(CB_COMMAND_QUEUE_LENGTH,
        sizeof(cb_host_frame_t), command_bytes, &command_control);
    if (cb_measure_requests == NULL || cb_measure_results == NULL ||
        cb_sense_requests == NULL || cb_sense_results == NULL ||
        cb_memory_requests == NULL || cb_memory_results == NULL ||
        cb_host_commands == NULL) {
        return false;
    }

    cb_comms_task_handle = xTaskCreateStatic(cb_comms_task, "comms",
        CB_TASK_STACK_WORDS, NULL, tskIDLE_PRIORITY + 2u,
        comms_stack, &comms_control);
    TaskHandle_t conductivity = xTaskCreateStatic(cb_conductivity_task, "cond",
        CB_TASK_STACK_WORDS, NULL, tskIDLE_PRIORITY + 1u,
        conductivity_stack, &conductivity_control);
    TaskHandle_t sensing = xTaskCreateStatic(cb_sensing_task, "sense",
        CB_TASK_STACK_WORDS, NULL, tskIDLE_PRIORITY + 1u,
        sensing_stack, &sensing_control);
    TaskHandle_t memory = xTaskCreateStatic(cb_memory_task, "memory",
        CB_TASK_STACK_WORDS, NULL, tskIDLE_PRIORITY + 1u,
        memory_stack, &memory_control);
    TaskHandle_t watchdog = xTaskCreateStatic(cb_watchdog_task, "watchdog",
        CB_WATCHDOG_STACK_WORDS, NULL, tskIDLE_PRIORITY + 3u,
        watchdog_stack, &watchdog_control);
    return cb_comms_task_handle != NULL && conductivity != NULL &&
        sensing != NULL && memory != NULL && watchdog != NULL;
}
