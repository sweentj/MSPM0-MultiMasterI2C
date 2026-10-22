#ifndef CB_TEST_BOARD_CONFIG_H
#define CB_TEST_BOARD_CONFIG_H

#include "test_i2c_driverlib.h"

#define CB_I2C ((I2C_Regs *) 1)
#define CB_GPIO ((void *) 2)
#define CB_SDA_PIN (1u << 0)
#define CB_SCL_PIN (1u << 1)

#endif
