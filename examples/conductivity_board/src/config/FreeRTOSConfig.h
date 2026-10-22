#ifndef CB_FREERTOS_CONFIG_H
#define CB_FREERTOS_CONFIG_H

#include <stdint.h>

#define configCPU_CLOCK_HZ                      (32000000UL)
#define configTICK_RATE_HZ                      (1000u)
#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  1
#define configMAX_PRIORITIES                    5
#define configMINIMAL_STACK_SIZE                128
#define configMAX_TASK_NAME_LEN                 12
#define configTICK_TYPE_WIDTH_IN_BITS            TICK_TYPE_WIDTH_32_BITS
#define configENABLE_MPU                        0
#define configUSE_PORT_OPTIMISED_TASK_SELECTION  0
#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        0
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES              0
#define configUSE_COUNTING_SEMAPHORES            0
#define configUSE_TASK_NOTIFICATIONS            1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES    1
#define configUSE_TIMERS                        0
#define configUSE_NEWLIB_REENTRANT               0
#define configCHECK_FOR_STACK_OVERFLOW           2
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
/* Standard SysTick tickless sleep. Deep STOP/STANDBY need a board timebase
 * port and clock-restoration policy; this example deliberately uses SLEEP0. */
#define configUSE_TICKLESS_IDLE                 1
#define configEXPECTED_IDLE_TIME_BEFORE_SLEEP    2
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xTaskGetCurrentTaskHandle        1
#define INCLUDE_uxTaskGetStackHighWaterMark       1

#ifndef __ASSEMBLER__
void cb_assert_failed(const char *file, int line);
#define configASSERT(condition) do { if (!(condition)) \
    cb_assert_failed(__FILE__, __LINE__); } while (0)
#endif

#endif
