#ifndef CB_SETTINGS_STORE_H
#define CB_SETTINGS_STORE_H

#include "product/common.h"

typedef struct {
    cb_status_t (*read)(unsigned slot, size_t offset, void *data, size_t length);
    cb_status_t (*erase)(unsigned slot);
    cb_status_t (*program)(unsigned slot, size_t offset,
        const void *data, size_t length);
} cb_store_io_t;

cb_status_t cb_store_load(const cb_store_io_t *io, cb_settings_t *settings,
    uint32_t *generation);
cb_status_t cb_store_save(const cb_store_io_t *io,
    const cb_settings_t *settings);

#endif
