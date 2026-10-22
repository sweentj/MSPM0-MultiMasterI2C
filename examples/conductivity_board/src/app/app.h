#ifndef CB_APP_H
#define CB_APP_H

#include "product/common.h"

/* Creates five static tasks and all queues. Called once before scheduling. */
bool cb_app_init(void);
/* Existing board wake ISR calls this after clearing its own interrupt flag. */
void comms_wake_from_isr(void);

#endif
