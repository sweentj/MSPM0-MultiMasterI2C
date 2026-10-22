#include "wrapper/hal/pca9615.h"
#include "config/project_config.h"

static cb_bridge_handle_t *bridge;
static bool acquired;

bool init_pca9615(void *bridge_handle)
{
    cb_bridge_handle_t *handle = bridge_handle;
    if (acquired || handle == NULL || handle->init == NULL ||
        handle->wait_ms == NULL || handle->set_enable == NULL ||
        handle->bus_idle == NULL) return false;
    if (!handle->init(handle->context)) return false;
    handle->set_enable(handle->context, false);
    bridge = handle;
    acquired = false;
    return true;
}

bool acquire_bridge(void)
{
    if (bridge == NULL) return false;
    if (acquired) return true;
    bridge->set_enable(bridge->context, true);
    if (!bridge->wait_ms(bridge->context, CB_BRIDGE_GUARD_MS)) {
        bridge->set_enable(bridge->context, false);
        return false;
    }
    /* A conservative guard is not a READY indication. The PCA9615 also waits
     * internally for bus idle/STOP before connecting; the host must retry. */
    acquired = true;
    return true;
}

bool release_bridge(void)
{
    if (bridge == NULL) return false;
    if (!acquired) return true;
    /* Keep EN high if a transfer is in progress. Comms can retry after STOP. */
    if (!bridge->bus_idle(bridge->context)) return false;
    bridge->set_enable(bridge->context, false);
    acquired = false;
    return true;
}

bool cb_bridge_is_acquired(void)
{
    return acquired;
}
