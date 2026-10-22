#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "config/board_config.h"
#include "product/protocol.h"
#include "wrapper/hal/i2c_target.h"
#include "task.h"

/* Model event priority and byte FIFOs; the production transport is linked
 * unchanged. No hardware or FreeRTOS implementation is needed for these tests. */
static uint8_t rx_fifo[64], tx_bytes[128], queued_frame[CB_I2C_FRAME_BYTES];
static size_t rx_head, rx_tail, tx_length, queued_length;
static uint32_t raw_interrupts, enabled_interrupts, target_status, gpio_levels;
static TickType_t ticks;
static unsigned iidx_reads, received_bytes, enqueues, critical_depth;
static bool accept_command, target_enabled;

void cb_test_enter_critical(void) { ++critical_depth; }
void cb_test_exit_critical(void)
{
    assert(critical_depth != 0u);
    --critical_depth;
}
TickType_t xTaskGetTickCountFromISR(void) { return ticks; }

void DL_I2C_setClockConfig(I2C_Regs *i2c, const DL_I2C_ClockConfig *clock)
{
    assert(i2c == CB_I2C && clock->clockSel == DL_I2C_CLOCK_BUSCLK &&
        clock->divideRatio == DL_I2C_CLOCK_DIVIDE_1);
}
void DL_I2C_disableController(I2C_Regs *i2c) { assert(i2c == CB_I2C); }
void DL_I2C_setAnalogGlitchFilterPulseWidth(I2C_Regs *i2c, unsigned width)
{ assert(i2c == CB_I2C && width == 50u); }
void DL_I2C_enableAnalogGlitchFilter(I2C_Regs *i2c) { assert(i2c == CB_I2C); }
void DL_I2C_setTargetAddressingMode(I2C_Regs *i2c, unsigned mode)
{ assert(i2c == CB_I2C && mode == 7u); }
void DL_I2C_setTargetOwnAddress(I2C_Regs *i2c, unsigned address)
{ assert(i2c == CB_I2C && address == CB_I2C_ADDRESS); }
void DL_I2C_enableTargetOwnAddress(I2C_Regs *i2c) { assert(i2c == CB_I2C); }
void DL_I2C_setTargetRXFIFOThreshold(I2C_Regs *i2c, unsigned count)
{ assert(i2c == CB_I2C && count == 1u); }
void DL_I2C_enableTargetClockStretching(I2C_Regs *i2c) { assert(i2c == CB_I2C); }
void DL_I2C_enableTargetTXEmptyOnTXRequest(I2C_Regs *i2c) { assert(i2c == CB_I2C); }
void DL_I2C_enableInterrupt(I2C_Regs *i2c, uint32_t mask)
{ assert(i2c == CB_I2C); enabled_interrupts |= mask; }
void DL_I2C_enableTarget(I2C_Regs *i2c)
{ assert(i2c == CB_I2C); target_enabled = true; }
void DL_I2C_disableTarget(I2C_Regs *i2c)
{ assert(i2c == CB_I2C); target_enabled = false; }
uint32_t DL_I2C_getTargetStatus(I2C_Regs *i2c)
{ assert(i2c == CB_I2C); return target_status; }
uint32_t DL_GPIO_readPins(void *port, uint32_t pins)
{ assert(port == CB_GPIO); return gpio_levels & pins; }
bool DL_I2C_isTargetRXFIFOEmpty(I2C_Regs *i2c)
{ assert(i2c == CB_I2C); return rx_head == rx_tail; }
uint8_t DL_I2C_receiveTargetData(I2C_Regs *i2c)
{
    assert(i2c == CB_I2C && rx_head < rx_tail);
    uint8_t byte = rx_fifo[rx_head++];
    if (rx_head < rx_tail) raw_interrupts |= DL_I2C_INTERRUPT_TARGET_RXFIFO_TRIGGER;
    ++received_bytes;
    return byte;
}
void DL_I2C_transmitTargetData(I2C_Regs *i2c, uint8_t byte)
{
    assert(i2c == CB_I2C && tx_length < sizeof(tx_bytes));
    tx_bytes[tx_length++] = byte;
}

DL_I2C_IIDX DL_I2C_getPendingInterrupt(I2C_Regs *i2c)
{
    static const struct { uint32_t bit; DL_I2C_IIDX event; } priority[] = {
        {DL_I2C_INTERRUPT_TARGET_RXFIFO_TRIGGER, DL_I2C_IIDX_TARGET_RXFIFO_TRIGGER},
        {DL_I2C_INTERRUPT_TARGET_TXFIFO_EMPTY, DL_I2C_IIDX_TARGET_TXFIFO_EMPTY},
        {DL_I2C_INTERRUPT_TARGET_STOP, DL_I2C_IIDX_TARGET_STOP},
        {DL_I2C_INTERRUPT_TARGET_RXFIFO_OVERFLOW, DL_I2C_IIDX_TARGET_RXFIFO_OVERFLOW}
    };
    assert(i2c == CB_I2C);
    ++iidx_reads;
    for (unsigned i = 0; i < sizeof(priority) / sizeof(priority[0]); ++i) {
        if ((raw_interrupts & enabled_interrupts & priority[i].bit) != 0u) {
            raw_interrupts &= ~priority[i].bit;
            return priority[i].event;
        }
    }
    return DL_I2C_IIDX_NO_INTERRUPT;
}
uint32_t DL_I2C_getRawInterruptStatus(I2C_Regs *i2c, uint32_t mask)
{ assert(i2c == CB_I2C); return raw_interrupts & mask; }
void DL_I2C_clearInterruptStatus(I2C_Regs *i2c, uint32_t mask)
{ assert(i2c == CB_I2C); raw_interrupts &= ~mask; }
void DL_I2C_flushTargetRXFIFO(I2C_Regs *i2c)
{
    assert(i2c == CB_I2C);
    rx_head = rx_tail = 0u;
    raw_interrupts &= ~DL_I2C_INTERRUPT_TARGET_RXFIFO_TRIGGER;
}

bool cb_comms_receive_from_isr(const uint8_t *frame, size_t length)
{
    assert(frame != NULL && length <= sizeof(queued_frame));
    ++enqueues;
    memcpy(queued_frame, frame, length);
    queued_length = length;
    return accept_command;
}

static void irq(void)
{
    unsigned previous_iidx = iidx_reads, previous_rx = received_bytes;
    size_t previous_tx = tx_length;
    ++ticks;
    cb_i2c_target_irq();
    assert(iidx_reads == previous_iidx + 1u);
    assert(received_bytes - previous_rx <= 1u && tx_length - previous_tx <= 1u);
    assert(cb_i2c_target_last_activity() == ticks);
}

static void service_pending(void)
{
    unsigned count = 0u;
    while ((raw_interrupts & enabled_interrupts) != 0u) {
        assert(++count <= 128u);
        irq();
    }
}

static void reset_transport(void)
{
    rx_head = rx_tail = tx_length = queued_length = 0u;
    raw_interrupts = enabled_interrupts = target_status = 0u;
    gpio_levels = CB_SDA_PIN | CB_SCL_PIN;
    enqueues = critical_depth = 0u;
    accept_command = true;
    cb_i2c_target_init();
    assert(target_enabled && cb_i2c_target_is_idle());
    assert((enabled_interrupts & (DL_I2C_INTERRUPT_TARGET_RXFIFO_TRIGGER |
        DL_I2C_INTERRUPT_TARGET_TXFIFO_EMPTY | DL_I2C_INTERRUPT_TARGET_STOP |
        DL_I2C_INTERRUPT_TARGET_RXFIFO_OVERFLOW)) != 0u);
}

static void host_write_bytes(const uint8_t *bytes, size_t length)
{
    for (size_t i = 0; i < length; ++i) {
        assert(rx_tail < sizeof(rx_fifo));
        rx_fifo[rx_tail++] = bytes[i];
        raw_interrupts |= DL_I2C_INTERRUPT_TARGET_RXFIFO_TRIGGER;
        irq();
    }
}

static void host_stop(void)
{
    raw_interrupts |= DL_I2C_INTERRUPT_TARGET_STOP;
    service_pending();
    rx_head = rx_tail = 0u;
}

static void host_read_bytes(size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        raw_interrupts |= DL_I2C_INTERRUPT_TARGET_TXFIFO_EMPTY;
        irq();
    }
}

static void test_write_busy_and_queue_full(void)
{
    const uint8_t command[] = {1u, CB_CMD_GET_CONFIG, 0x53u, 0u};
    reset_transport();
    host_write_bytes(command, sizeof(command));
    assert(enqueues == 0u);
    host_stop();
    assert(enqueues == 1u && queued_length == sizeof(command) &&
        memcmp(command, queued_frame, sizeof(command)) == 0);
    host_read_bytes(CB_RESPONSE_HEADER_BYTES);
    const uint8_t busy[] = {1u, CB_CMD_GET_CONFIG | 0x80u, 0x53u, CB_BUSY, 0u};
    assert(tx_length == sizeof(busy) && memcmp(tx_bytes, busy, sizeof(busy)) == 0);
    host_stop();
    host_stop();
    assert(enqueues == 1u); /* Read STOPs and empty STOPs enqueue nothing. */

    accept_command = false;
    tx_length = 0u;
    host_write_bytes(command, sizeof(command));
    host_stop();
    host_read_bytes(CB_RESPONSE_HEADER_BYTES);
    assert(enqueues == 2u && tx_bytes[2] == 0x53u && tx_bytes[3] == CB_QUEUE_FULL);
    host_stop();
}

static void test_short_and_bad_opcode_frames(void)
{
    const uint8_t bad_opcode[] = {1u, 0xffu, 77u, 0u};
    cb_command_t decoded;
    reset_transport();
    host_write_bytes(bad_opcode, sizeof(bad_opcode));
    host_stop();
    assert(enqueues == 1u && cb_protocol_decode(queued_frame, queued_length,
        &decoded) == CB_UNSUPPORTED);
    host_read_bytes(CB_RESPONSE_HEADER_BYTES);
    /* The immediate BUSY header is always encodable, even for opcode bit7. */
    assert(tx_bytes[0] == 1u && tx_bytes[1] == 0xffu && tx_bytes[2] == 77u &&
        tx_bytes[3] == CB_BUSY);
    host_stop();

    const uint8_t short_frame[] = {1u};
    host_write_bytes(short_frame, sizeof(short_frame));
    host_stop();
    assert(enqueues == 2u && cb_protocol_decode(queued_frame, queued_length,
        &decoded) == CB_INVALID_ARGUMENT);
}

static void test_immediate_read_with_pending_stop(void)
{
    const uint8_t command[] = {1u, CB_CMD_GET_RESULT, 60u, 0u};
    reset_transport();
    host_write_bytes(command, sizeof(command));
    /* An immediate read can raise TX_EMPTY before the write's STOP IRQ runs.
     * It must enqueue the write and snapshot its BUSY response first. */
    raw_interrupts |= DL_I2C_INTERRUPT_TARGET_STOP |
        DL_I2C_INTERRUPT_TARGET_TXFIFO_EMPTY;
    irq();
    assert(enqueues == 1u &&
        (raw_interrupts & DL_I2C_INTERRUPT_TARGET_STOP) == 0u);
    host_read_bytes(CB_RESPONSE_HEADER_BYTES - 1u);
    assert(tx_bytes[1] == (CB_CMD_GET_RESULT | 0x80u) &&
        tx_bytes[2] == 60u && tx_bytes[3] == CB_BUSY);

    uint8_t completed[CB_I2C_FRAME_BYTES];
    size_t length = cb_protocol_encode(CB_CMD_GET_RESULT, 60u, CB_TIMEOUT,
        NULL, 0u, completed, sizeof(completed));
    cb_i2c_target_publish(completed, length);
    tx_length = 0u;
    raw_interrupts |= DL_I2C_INTERRUPT_TARGET_STOP |
        DL_I2C_INTERRUPT_TARGET_TXFIFO_EMPTY;
    irq();
    host_read_bytes(length - 1u);
    assert(memcmp(tx_bytes, completed, length) == 0 && enqueues == 1u);
    host_stop();
    assert(enqueues == 1u);
}

static void test_coherent_response_snapshot(void)
{
    uint8_t first[CB_I2C_FRAME_BYTES], second[CB_I2C_FRAME_BYTES];
    const uint8_t payload1[] = {0x11u, 0x22u, 0x33u};
    const uint8_t payload2[] = {0xaau, 0xbbu};
    reset_transport();
    size_t first_length = cb_protocol_encode(CB_CMD_GET_RESULT, 9u, CB_OK,
        payload1, sizeof(payload1), first, sizeof(first));
    size_t second_length = cb_protocol_encode(CB_CMD_GET_STATUS, 10u, CB_BUSY,
        payload2, sizeof(payload2), second, sizeof(second));
    cb_i2c_target_publish(first, first_length);
    assert(critical_depth == 0u);
    host_read_bytes(2u);
    cb_i2c_target_publish(second, second_length);
    host_read_bytes(CB_I2C_FRAME_BYTES + 2u - 2u);
    assert(tx_length == CB_I2C_FRAME_BYTES + 2u &&
        memcmp(tx_bytes, first, first_length) == 0);
    for (size_t i = first_length; i < tx_length; ++i) assert(tx_bytes[i] == 0u);
    host_stop();
    tx_length = 0u;
    host_read_bytes(second_length);
    assert(memcmp(tx_bytes, second, second_length) == 0);
    host_stop();
}

static void test_overlong_and_overflow_recovery(void)
{
    uint8_t too_long[CB_I2C_FRAME_BYTES + 5u] = {1u, CB_CMD_SET_CONFIG, 31u, 16u};
    const uint8_t next[] = {1u, CB_CMD_GET_STATUS, 32u, 0u};
    reset_transport();
    host_write_bytes(too_long, sizeof(too_long));
    host_stop();
    assert(enqueues == 0u);
    host_read_bytes(CB_RESPONSE_HEADER_BYTES);
    assert(tx_bytes[2] == 31u && tx_bytes[3] == CB_INVALID_ARGUMENT);
    host_stop();
    host_write_bytes(next, sizeof(next));
    host_stop();
    assert(enqueues == 1u && queued_length == sizeof(next) &&
        memcmp(queued_frame, next, sizeof(next)) == 0);

    reset_transport();
    host_write_bytes(next, sizeof(next));
    /* STOP has higher IIDX priority than overflow. The STOP handler must see
     * and clear the raw overflow now rather than poisoning the next frame. */
    raw_interrupts |= DL_I2C_INTERRUPT_TARGET_RXFIFO_OVERFLOW;
    host_stop();
    assert(enqueues == 0u && raw_interrupts == 0u);
    host_read_bytes(CB_RESPONSE_HEADER_BYTES);
    assert(tx_bytes[2] == 32u && tx_bytes[3] == CB_INVALID_ARGUMENT);
    host_stop();
    host_write_bytes(next, sizeof(next));
    host_stop();
    assert(enqueues == 1u);

    reset_transport();
    host_write_bytes(next, sizeof(next));
    raw_interrupts |= DL_I2C_INTERRUPT_TARGET_RXFIFO_OVERFLOW;
    irq(); /* Also recover when overflow itself is serviced before STOP. */
    host_stop();
    assert(enqueues == 0u);
    host_read_bytes(CB_RESPONSE_HEADER_BYTES);
    assert(tx_bytes[3] == CB_INVALID_ARGUMENT);
    host_stop();
    host_write_bytes(next, sizeof(next));
    host_stop();
    assert(enqueues == 1u);
}

static void test_one_byte_service_and_idle(void)
{
    const uint8_t command[] = {1u, CB_CMD_GET_STATUS, 88u, 0u};
    reset_transport();
    memcpy(rx_fifo, command, sizeof(command));
    rx_tail = sizeof(command);
    raw_interrupts |= DL_I2C_INTERRUPT_TARGET_RXFIFO_TRIGGER |
        DL_I2C_INTERRUPT_TARGET_STOP;
    irq();
    assert(rx_head == 1u && enqueues == 0u);
    service_pending();
    assert(enqueues == 1u && queued_length == sizeof(command));
    target_status = DL_I2C_TARGET_STATUS_BUS_BUSY;
    assert(!cb_i2c_target_is_idle());
    target_status = 0u;
    gpio_levels &= ~CB_SDA_PIN;
    assert(!cb_i2c_target_is_idle());
    gpio_levels |= CB_SDA_PIN;
    assert(cb_i2c_target_is_idle());
    cb_i2c_target_set_online(false);
    assert(!target_enabled);
    cb_i2c_target_set_online(true);
    assert(target_enabled);
}

int main(void)
{
    test_write_busy_and_queue_full();
    test_short_and_bad_opcode_frames();
    test_immediate_read_with_pending_stop();
    test_coherent_response_snapshot();
    test_overlong_and_overflow_recovery();
    test_one_byte_service_and_idle();
    puts("I2C target framing, snapshots, overflow recovery and bounded ISR passed.");
    return 0;
}
