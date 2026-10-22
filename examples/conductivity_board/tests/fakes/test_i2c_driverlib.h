#ifndef CB_TEST_I2C_DRIVERLIB_H
#define CB_TEST_I2C_DRIVERLIB_H

#include <stdbool.h>
#include <stdint.h>

typedef struct { uint32_t unused; } I2C_Regs;
typedef struct { unsigned clockSel, divideRatio; } DL_I2C_ClockConfig;

/* Real IIDX order: RX trigger precedes STOP; RX overflow follows STOP. */
typedef enum {
    DL_I2C_IIDX_NO_INTERRUPT = 0,
    DL_I2C_IIDX_TARGET_RXFIFO_TRIGGER = 0x13,
    DL_I2C_IIDX_TARGET_TXFIFO_EMPTY = 0x16,
    DL_I2C_IIDX_TARGET_STOP = 0x18,
    DL_I2C_IIDX_TARGET_RXFIFO_OVERFLOW = 0x1e
} DL_I2C_IIDX;

#define DL_I2C_CLOCK_BUSCLK 1u
#define DL_I2C_CLOCK_DIVIDE_1 1u
#define DL_I2C_ANALOG_GLITCH_FILTER_WIDTH_50NS 50u
#define DL_I2C_TARGET_ADDRESSING_MODE_7_BIT 7u
#define DL_I2C_RX_FIFO_LEVEL_BYTES_1 1u
#define DL_I2C_INTERRUPT_TARGET_RXFIFO_TRIGGER (1u << 0)
#define DL_I2C_INTERRUPT_TARGET_TXFIFO_EMPTY (1u << 1)
#define DL_I2C_INTERRUPT_TARGET_STOP (1u << 2)
#define DL_I2C_INTERRUPT_TARGET_RXFIFO_OVERFLOW (1u << 3)
#define DL_I2C_TARGET_STATUS_BUS_BUSY (1u << 0)

void DL_I2C_setClockConfig(I2C_Regs *, const DL_I2C_ClockConfig *);
void DL_I2C_disableController(I2C_Regs *);
void DL_I2C_setAnalogGlitchFilterPulseWidth(I2C_Regs *, unsigned);
void DL_I2C_enableAnalogGlitchFilter(I2C_Regs *);
void DL_I2C_setTargetAddressingMode(I2C_Regs *, unsigned);
void DL_I2C_setTargetOwnAddress(I2C_Regs *, unsigned);
void DL_I2C_enableTargetOwnAddress(I2C_Regs *);
void DL_I2C_setTargetRXFIFOThreshold(I2C_Regs *, unsigned);
void DL_I2C_enableTargetClockStretching(I2C_Regs *);
void DL_I2C_enableTargetTXEmptyOnTXRequest(I2C_Regs *);
void DL_I2C_enableInterrupt(I2C_Regs *, uint32_t);
void DL_I2C_enableTarget(I2C_Regs *);
void DL_I2C_disableTarget(I2C_Regs *);
uint32_t DL_I2C_getTargetStatus(I2C_Regs *);
uint32_t DL_GPIO_readPins(void *, uint32_t);
bool DL_I2C_isTargetRXFIFOEmpty(I2C_Regs *);
uint8_t DL_I2C_receiveTargetData(I2C_Regs *);
void DL_I2C_transmitTargetData(I2C_Regs *, uint8_t);
DL_I2C_IIDX DL_I2C_getPendingInterrupt(I2C_Regs *);
uint32_t DL_I2C_getRawInterruptStatus(I2C_Regs *, uint32_t);
void DL_I2C_clearInterruptStatus(I2C_Regs *, uint32_t);
void DL_I2C_flushTargetRXFIFO(I2C_Regs *);

#endif
