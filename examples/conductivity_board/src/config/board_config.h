#ifndef CB_BOARD_CONFIG_H
#define CB_BOARD_CONFIG_H

#include <ti/driverlib/driverlib.h>
#include <ti/driverlib/m0p/dl_core.h>

/* MSPM0L1116SRGER, RGE 24-pin VQFN. MCU port numbers are not package pins. */
#define CB_CPU_HZ             (32000000u)
#define CB_SPI_HZ             (1000000u)
#define CB_SPI                SPI0
#define CB_I2C                I2C0
#define CB_BRIDGE_TIMER       TIMG0
#define CB_BRIDGE_TIMER_IRQ   TIMG0_INT_IRQn
#define CB_GPIO               GPIOA
#define CB_ADC_CS_PIN         DL_GPIO_PIN_25
#define CB_ADC_CS_IOMUX       IOMUX_PINCM55
#define CB_DAC_CS_PIN         DL_GPIO_PIN_26
#define CB_DAC_CS_IOMUX       IOMUX_PINCM59
#define CB_BRIDGE_EN_PIN      DL_GPIO_PIN_18
#define CB_BRIDGE_EN_IOMUX    IOMUX_PINCM40
#define CB_SDA_PIN            DL_GPIO_PIN_0
#define CB_SCL_PIN            DL_GPIO_PIN_1

/* Correct debug mapping: PA19=SWDIO (RGE pin15), PA20=SWCLK (RGE pin16).
 * They are left in their reset/debug function. The wake GPIO is user-owned. */

#endif
