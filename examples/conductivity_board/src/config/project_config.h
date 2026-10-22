#ifndef CB_PROJECT_CONFIG_H
#define CB_PROJECT_CONFIG_H

/* EDIT HERE: host address, task resources, sensor profile, and session timing. */
#define CB_I2C_ADDRESS              (0x32u)
#define CB_I2C_FRAME_BYTES          (32u)
#define CB_COMMAND_QUEUE_LENGTH     (4u)
#define CB_TASK_STACK_WORDS         (256u)
#define CB_WATCHDOG_STACK_WORDS     (128u)
#define CB_HEALTH_INTERVAL_MS       (250u)
#define CB_HEALTH_DEADLINE_MS       (4000u)
#define CB_BRIDGE_GUARD_MS          (12u)
#define CB_COMMS_SESSION_MS         (2000u)
#define CB_SPI_TIMEOUT_MS           (20u)
#define CB_STORAGE_SLOT_BYTES       (1024u)
#define CB_SETTINGS_BYTES           (16u)

/* The analog input/reference wiring was not specified. Confirm the profile
 * below before enabling real acquisition. Register/ID bench tests still work. */
#ifndef CB_SENSOR_PROFILE_CONFIRMED
#define CB_SENSOR_PROFILE_CONFIRMED (0)
#endif
#ifndef CB_USE_SENSOR_STUBS
#define CB_USE_SENSOR_STUBS          (0)
#endif

#define CB_DEFAULT_DAC_CODE         (0u)
#define CB_DEFAULT_ADC_CHANNEL      (0x8001u) /* CH0: AIN0/AIN1, setup 0. */
#define CB_DEFAULT_ADC_CONFIG       (0x0870u) /* Bipolar, buffered, internal ref. */
#define CB_DEFAULT_ADC_FILTER       (0x060180u)
#define CB_DEFAULT_TIMEOUT_MS       (1500u)

#endif
