#ifndef CB_TEST_FREERTOS_H
#define CB_TEST_FREERTOS_H

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The I2C transport test exercises the real ISR without a host RTOS port. */
typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef unsigned UBaseType_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdMS_TO_TICKS(milliseconds) ((TickType_t) (milliseconds))
#define portYIELD_FROM_ISR(woken) ((void) (woken))
void cb_test_enter_critical(void);
void cb_test_exit_critical(void);
#define taskENTER_CRITICAL() cb_test_enter_critical()
#define taskEXIT_CRITICAL() cb_test_exit_critical()
#define configASSERT(condition) assert(condition)

#endif
