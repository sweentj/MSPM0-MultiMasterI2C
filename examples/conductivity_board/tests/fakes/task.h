#ifndef CB_TEST_TASK_H
#define CB_TEST_TASK_H

#include "FreeRTOS.h"

typedef void *TaskHandle_t;
typedef enum { eSetBits } eNotifyAction;

TickType_t xTaskGetTickCount(void);
TickType_t xTaskGetTickCountFromISR(void);
BaseType_t xTaskNotifyWait(uint32_t clear_entry, uint32_t clear_exit,
    uint32_t *value, TickType_t timeout);
BaseType_t xTaskNotifyFromISR(TaskHandle_t task, uint32_t value,
    eNotifyAction action, BaseType_t *woken);


#endif
