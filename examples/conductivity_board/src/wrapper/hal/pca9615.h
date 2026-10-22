#ifndef CB_PCA9615_H
#define CB_PCA9615_H

#include "wrapper/hal/board_hal.h"

/* Only comms calls these task APIs. The static handle's wait_ms callback starts
 * a hardware one-shot timer and blocks on its completion semaphore with a
 * timeout. Supplies are always on; this driver controls EN only. */
bool init_pca9615(void *bridge_handle);
bool acquire_bridge(void);
bool release_bridge(void);
bool cb_bridge_is_acquired(void);

#endif
