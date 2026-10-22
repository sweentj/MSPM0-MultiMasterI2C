#ifndef CB_TEST_QUEUE_H
#define CB_TEST_QUEUE_H

#include "FreeRTOS.h"

/* A single-item queue is sufficient for the task's typed request/result tests. */
typedef struct {
    size_t item_size;
    unsigned count;
    uint8_t data[128];
} TestQueue;
typedef TestQueue *QueueHandle_t;

BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout);
BaseType_t xQueueSendFromISR(QueueHandle_t queue, const void *item,
    BaseType_t *woken);
BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t timeout);
UBaseType_t uxQueueMessagesWaiting(QueueHandle_t queue);

#endif
