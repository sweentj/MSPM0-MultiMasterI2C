#ifndef CB_SETTINGS_H
#define CB_SETTINGS_H

#include "product/common.h"
#include "config/project_config.h"

void cb_settings_defaults(cb_settings_t *settings);
bool cb_settings_valid(const cb_settings_t *settings);
void cb_settings_encode(const cb_settings_t *settings,
    uint8_t bytes[CB_SETTINGS_BYTES]);
cb_status_t cb_settings_decode(const uint8_t *bytes, size_t length,
    cb_settings_t *settings);

#endif
