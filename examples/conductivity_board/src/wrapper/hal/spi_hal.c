#include "wrapper/hal/board_hal.h"
#include "config/board_config.h"
#include "FreeRTOS.h"
#include "task.h"

/* The sensing task is the sole owner. CS stays low across the entire frame. */
cb_status_t cb_spi_transfer(cb_spi_device_t device, const uint8_t *tx,
    uint8_t *rx, size_t length, uint32_t timeout_ms)
{
    if ((device != CB_SPI_ADC && device != CB_SPI_DAC) || length == 0u ||
        timeout_ms == 0u || (tx == NULL && rx == NULL)) {
        return CB_INVALID_ARGUMENT;
    }
    uint32_t selected = device == CB_SPI_ADC ? CB_ADC_CS_PIN : CB_DAC_CS_PIN;
    uint32_t started = cb_time_ms();
    cb_status_t result = CB_OK;
    DL_GPIO_setPins(CB_GPIO, CB_ADC_CS_PIN | CB_DAC_CS_PIN);
    /* ADC: data captured rising (mode3). DAC: captured falling (mode2).
     * Both idle high, but their phase differs. Switch only with CS high. */
    DL_SPI_disable(CB_SPI);
    DL_SPI_setFrameFormat(CB_SPI, device == CB_SPI_ADC
        ? DL_SPI_FRAME_FORMAT_MOTO3_POL1_PHA1
        : DL_SPI_FRAME_FORMAT_MOTO3_POL1_PHA0);
    DL_SPI_enable(CB_SPI);
    DL_GPIO_clearPins(CB_GPIO, selected);

    for (size_t i = 0u; i < length; ++i) {
        while (DL_SPI_isTXFIFOFull(CB_SPI)) {
            if ((uint32_t) (cb_time_ms() - started) >= timeout_ms) {
                result = CB_TIMEOUT;
                goto finished;
            }
            vTaskDelay(1u);
        }
        DL_SPI_transmitData8(CB_SPI, tx == NULL ? 0xFFu : tx[i]);
        while (DL_SPI_isRXFIFOEmpty(CB_SPI)) {
            if ((uint32_t) (cb_time_ms() - started) >= timeout_ms) {
                result = CB_TIMEOUT;
                goto finished;
            }
            /* A byte takes 8us at 1MHz. Wait only in task context. */
            taskYIELD();
        }
        uint8_t received = DL_SPI_receiveData8(CB_SPI);
        if (rx != NULL) { rx[i] = received; }
    }
    while (DL_SPI_isBusy(CB_SPI)) {
        if ((uint32_t) (cb_time_ms() - started) >= timeout_ms) {
            result = CB_TIMEOUT;
            break;
        }
        taskYIELD();
    }

finished:
    DL_GPIO_setPins(CB_GPIO, selected);
    if (result != CB_OK) {
        /* A peripheral reset removes stale RX/TX bytes after a timeout. */
        DL_SPI_disable(CB_SPI);
        DL_SPI_reset(CB_SPI);
        DL_SPI_enablePower(CB_SPI);
        delay_cycles(32u);
        const DL_SPI_ClockConfig clock = {
            DL_SPI_CLOCK_BUSCLK, DL_SPI_CLOCK_DIVIDE_RATIO_1};
        const DL_SPI_Config config = {
            DL_SPI_MODE_CONTROLLER, DL_SPI_FRAME_FORMAT_MOTO3_POL1_PHA1,
            DL_SPI_PARITY_NONE, DL_SPI_DATA_SIZE_8,
            DL_SPI_BIT_ORDER_MSB_FIRST, DL_SPI_CHIP_SELECT_NONE};
        DL_SPI_setClockConfig(CB_SPI, &clock);
        DL_SPI_init(CB_SPI, &config);
        DL_SPI_setBitRateSerialClockDivider(CB_SPI,
            CB_CPU_HZ / (2u * CB_SPI_HZ) - 1u);
        DL_SPI_enable(CB_SPI);
    }
    return result;
}
