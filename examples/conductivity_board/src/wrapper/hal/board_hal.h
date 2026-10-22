#ifndef CB_BOARD_HAL_H
#define CB_BOARD_HAL_H

#include "product/common.h"

typedef enum { CB_SPI_ADC = 0, CB_SPI_DAC = 1 } cb_spi_device_t;

/* All blocking board APIs are task-only. Init runs before the scheduler. */
void cb_board_init(void);
void cb_board_start_irqs(void);
cb_status_t cb_spi_transfer(cb_spi_device_t device, const uint8_t *tx,
    uint8_t *rx, size_t length, uint32_t timeout_ms);
void cb_delay_ms(uint32_t milliseconds);
uint32_t cb_time_ms(void); /* Monotonic modulo 2^32, task context. */
cb_status_t cb_rtc_get(cb_datetime_t *time);
cb_status_t cb_rtc_set(const cb_datetime_t *time);
void cb_watchdog_start(void);
void cb_watchdog_feed(void);
uint32_t cb_board_reset_cause(void);

/* One-shot timer: caller owns a dedicated completion semaphore. */
typedef struct {
    void *context;
    bool (*init)(void *context);
    bool (*wait_ms)(void *context, uint32_t milliseconds);
    void (*set_enable)(void *context, bool enabled);
    bool (*bus_idle)(void *context);
} cb_bridge_handle_t;
cb_bridge_handle_t *cb_board_bridge_handle(void);

/* Fixed two-slot flash backend. Offset/length must be 8-byte aligned to write. */
cb_status_t cb_flash_read(unsigned slot, size_t offset, void *data, size_t length);
cb_status_t cb_flash_erase(unsigned slot);
cb_status_t cb_flash_program(unsigned slot, size_t offset,
    const void *data, size_t length);

#endif
