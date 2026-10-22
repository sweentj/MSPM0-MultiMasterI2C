#ifndef CB_I2C_TARGET_H
#define CB_I2C_TARGET_H

#include "product/common.h"

void cb_i2c_target_init(void);
void cb_i2c_target_publish(const uint8_t *frame, size_t length);
void cb_i2c_target_set_online(bool online);
bool cb_i2c_target_is_idle(void);
uint32_t cb_i2c_target_last_activity(void); /* FreeRTOS ticks, wrap-safe. */
/* Implemented by comms_task.c; called on a complete write from the ISR. */
bool cb_comms_receive_from_isr(const uint8_t *frame, size_t length);
void cb_i2c_target_irq(void);

#endif
