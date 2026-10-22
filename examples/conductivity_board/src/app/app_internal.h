#ifndef CB_APP_INTERNAL_H
#define CB_APP_INTERNAL_H

#include "app/app.h"
#include "config/project_config.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

/* Small, typed messages. A request owns a copy of its settings until complete. */
typedef struct {
    uint8_t request_id;
    cb_settings_t settings;
} cb_measure_request_t;

typedef struct {
    uint8_t request_id;
    cb_sample_t sample;
} cb_measure_result_t;

typedef struct {
    uint8_t request_id;
    cb_settings_t settings;
} cb_memory_request_t;

typedef struct {
    bool startup_load;
    uint8_t request_id;
    cb_status_t status;
    cb_settings_t settings;
} cb_memory_result_t;

typedef struct {
    size_t length;
    uint8_t bytes[CB_I2C_FRAME_BYTES];
} cb_host_frame_t;

typedef enum {
    CB_HEALTH_CONDUCTIVITY,
    CB_HEALTH_SENSING,
    CB_HEALTH_COMMS,
    CB_HEALTH_MEMORY,
    CB_HEALTH_TASK_COUNT
} cb_health_task_t;

#define CB_COMMS_WORK (1u << 0)
#define CB_COMMS_WAKE (1u << 1)

extern QueueHandle_t cb_measure_requests;
extern QueueHandle_t cb_measure_results;
extern QueueHandle_t cb_sense_requests;
extern QueueHandle_t cb_sense_results;
extern QueueHandle_t cb_memory_requests;
extern QueueHandle_t cb_memory_results;
extern QueueHandle_t cb_host_commands;
extern TaskHandle_t cb_comms_task_handle;

/* Queue waits wake periodically so a healthy idle task remains supervised. */
TickType_t cb_health_wait(void);
void cb_app_heartbeat(cb_health_task_t task);
bool cb_app_tasks_healthy(void);
void cb_comms_notify(void);

void cb_conductivity_task(void *argument);
void cb_sensing_task(void *argument);
void cb_comms_task(void *argument);
void cb_memory_task(void *argument);
void cb_watchdog_task(void *argument);

#endif
