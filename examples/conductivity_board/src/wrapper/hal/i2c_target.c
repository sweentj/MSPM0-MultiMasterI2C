#include "wrapper/hal/i2c_target.h"
#include "config/board_config.h"
#include "config/project_config.h"
#include "product/protocol.h"
#include "FreeRTOS.h"
#include "task.h"

#include <string.h>

static uint8_t received[CB_I2C_FRAME_BYTES];
static size_t received_length;
static bool overflow;
static uint8_t response[CB_I2C_FRAME_BYTES];
static uint8_t tx_snapshot[CB_I2C_FRAME_BYTES];
static size_t response_length;
static size_t tx_position;
static bool snapshot_valid;
static volatile uint32_t last_activity;

void cb_i2c_target_init(void)
{
    const DL_I2C_ClockConfig clock = {
        .clockSel = DL_I2C_CLOCK_BUSCLK,
        .divideRatio = DL_I2C_CLOCK_DIVIDE_1,
    };
    DL_I2C_setClockConfig(CB_I2C, &clock);
    DL_I2C_disableController(CB_I2C);
    DL_I2C_setAnalogGlitchFilterPulseWidth(CB_I2C,
        DL_I2C_ANALOG_GLITCH_FILTER_WIDTH_50NS);
    DL_I2C_enableAnalogGlitchFilter(CB_I2C);
    DL_I2C_setTargetAddressingMode(CB_I2C, DL_I2C_TARGET_ADDRESSING_MODE_7_BIT);
    DL_I2C_setTargetOwnAddress(CB_I2C, CB_I2C_ADDRESS);
    DL_I2C_enableTargetOwnAddress(CB_I2C);
    DL_I2C_setTargetRXFIFOThreshold(CB_I2C, DL_I2C_RX_FIFO_LEVEL_BYTES_1);
    DL_I2C_enableTargetClockStretching(CB_I2C);
    /* TX_EMPTY is requested only when the host is waiting for another byte.
     * Exactly one byte is written per IRQ; no FIFO fill loops in the ISR. */
    DL_I2C_enableTargetTXEmptyOnTXRequest(CB_I2C);
    DL_I2C_enableInterrupt(CB_I2C,
        DL_I2C_INTERRUPT_TARGET_RXFIFO_TRIGGER |
        DL_I2C_INTERRUPT_TARGET_TXFIFO_EMPTY |
        DL_I2C_INTERRUPT_TARGET_RXFIFO_OVERFLOW |
        DL_I2C_INTERRUPT_TARGET_STOP);
    received_length = 0u;
    overflow = false;
    snapshot_valid = false;
    response_length = cb_protocol_encode(CB_CMD_GET_STATUS, 0u, CB_BUSY,
        NULL, 0u, response, sizeof(response));
    DL_I2C_enableTarget(CB_I2C);
}

void cb_i2c_target_publish(const uint8_t *frame, size_t length)
{
    if (frame == NULL || length < CB_RESPONSE_HEADER_BYTES ||
        length > sizeof(response)) { return; }
    taskENTER_CRITICAL();
    memcpy(response, frame, length);
    response_length = length;
    taskEXIT_CRITICAL();
}

void cb_i2c_target_set_online(bool online)
{
    if (online) { DL_I2C_enableTarget(CB_I2C); }
    else { DL_I2C_disableTarget(CB_I2C); }
}

bool cb_i2c_target_is_idle(void)
{
    uint32_t lines = CB_SDA_PIN | CB_SCL_PIN;
    return (DL_I2C_getTargetStatus(CB_I2C) &
        DL_I2C_TARGET_STATUS_BUS_BUSY) == 0u &&
        DL_GPIO_readPins(CB_GPIO, lines) == lines;
}

uint32_t cb_i2c_target_last_activity(void) { return last_activity; }

static void receive_byte(void)
{
    if (!DL_I2C_isTargetRXFIFOEmpty(CB_I2C)) {
        uint8_t byte = DL_I2C_receiveTargetData(CB_I2C);
        if (received_length < sizeof(received)) {
            received[received_length++] = byte;
        } else { overflow = true; }
    }
}

static void transmit_byte(void)
{
    if (!snapshot_valid) {
        /* Task publication cannot preempt an ISR, so this is a coherent copy. */
        memcpy(tx_snapshot, response, response_length);
        memset(tx_snapshot + response_length, 0,
            sizeof(tx_snapshot) - response_length);
        snapshot_valid = true;
        tx_position = 0u;
    }
    uint8_t byte = tx_position < sizeof(tx_snapshot)
        ? tx_snapshot[tx_position++] : 0u;
    DL_I2C_transmitTargetData(CB_I2C, byte);
}

static void complete_write(void)
{
    if (received_length != 0u || overflow) {
        uint8_t opcode = received_length > 1u ? received[1] & 0x7Fu : 0u;
        uint8_t request_id = received_length > 2u ? received[2] : 0u;
        cb_status_t status = overflow ? CB_INVALID_ARGUMENT : CB_BUSY;
        /* Publish BUSY before waking comms; an immediate host read must not
         * mistake the previous command's response for this command's result. */
        response_length = cb_protocol_encode(opcode, request_id, status,
            NULL, 0u, response, sizeof(response));
        if (!overflow && !cb_comms_receive_from_isr(received, received_length)) {
            response_length = cb_protocol_encode(opcode, request_id,
                CB_QUEUE_FULL, NULL, 0u, response, sizeof(response));
        }
    }
    received_length = 0u;
    overflow = false;
    snapshot_valid = false;
    tx_position = 0u;
}

static void complete_stop(void)
{
    /* Overflow has lower IIDX priority than STOP. Consume it here so a
     * delayed overflow event cannot poison the following transaction. */
    if (DL_I2C_getRawInterruptStatus(CB_I2C,
            DL_I2C_INTERRUPT_TARGET_RXFIFO_OVERFLOW) != 0u) {
        overflow = true;
        DL_I2C_clearInterruptStatus(CB_I2C,
            DL_I2C_INTERRUPT_TARGET_RXFIFO_OVERFLOW);
    }
    complete_write();
}

void cb_i2c_target_irq(void)
{
    /* One IIDX read, one event, no loops or blocking DriverLib calls. */
    DL_I2C_IIDX event = DL_I2C_getPendingInterrupt(CB_I2C);
    last_activity = (uint32_t) xTaskGetTickCountFromISR();
    switch (event) {
    case DL_I2C_IIDX_TARGET_RXFIFO_TRIGGER:
        receive_byte();
        break;
    case DL_I2C_IIDX_TARGET_TXFIFO_EMPTY:
        /* TX_EMPTY outranks STOP. Finalize an earlier write/read STOP before
         * starting this read's snapshot, even when the host polls immediately. */
        if (DL_I2C_getRawInterruptStatus(CB_I2C,
                DL_I2C_INTERRUPT_TARGET_STOP) != 0u) {
            DL_I2C_clearInterruptStatus(CB_I2C, DL_I2C_INTERRUPT_TARGET_STOP);
            complete_stop();
        }
        transmit_byte();
        break;
    case DL_I2C_IIDX_TARGET_RXFIFO_OVERFLOW:
        overflow = true;
        break;
    case DL_I2C_IIDX_TARGET_STOP:
        complete_stop();
        break;
    default:
        break;
    }
}
