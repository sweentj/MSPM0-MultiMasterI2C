#include "wrapper/hal/board_hal.h"
#include "wrapper/hal/i2c_target.h"
#include "config/board_config.h"
#include "FreeRTOS.h"
#include "task.h"

static uint32_t reset_cause;

void cb_board_init(void)
{
    reset_cause = (uint32_t) DL_SYSCTL_getResetCause();
    DL_GPIO_reset(CB_GPIO);
    DL_SPI_reset(CB_SPI);
    DL_I2C_reset(CB_I2C);
    DL_TimerG_reset(CB_BRIDGE_TIMER);
    DL_GPIO_enablePower(CB_GPIO);
    DL_SPI_enablePower(CB_SPI);
    DL_I2C_enablePower(CB_I2C);
    DL_TimerG_enablePower(CB_BRIDGE_TIMER);
    DL_RTC_Common_enablePower(RTC_B);
    delay_cycles(32u);

    DL_SYSCTL_setMCLKDivider(DL_SYSCTL_MCLK_DIVIDER_DISABLE);
    DL_SYSCTL_setSYSOSCFreq(DL_SYSCTL_SYSOSC_FREQ_BASE);
    DL_SYSCTL_setPowerPolicyRUN0SLEEP0();
    DL_FlashCTL_setWaitState(FLASHCTL, 1u);

    /* Preload safe levels before enabling the output drivers. */
    DL_GPIO_setPins(CB_GPIO, CB_ADC_CS_PIN | CB_DAC_CS_PIN);
    DL_GPIO_clearPins(CB_GPIO, CB_BRIDGE_EN_PIN);
    DL_GPIO_initDigitalOutput(CB_ADC_CS_IOMUX);
    DL_GPIO_initDigitalOutput(CB_DAC_CS_IOMUX);
    DL_GPIO_initDigitalOutput(CB_BRIDGE_EN_IOMUX);
    DL_GPIO_enableOutput(CB_GPIO,
        CB_ADC_CS_PIN | CB_DAC_CS_PIN | CB_BRIDGE_EN_PIN);

    DL_GPIO_initPeripheralOutputFunction(IOMUX_PINCM20,
        IOMUX_PINCM20_PF_SPI0_PICO); /* PA9 MOSI */
    DL_GPIO_initPeripheralInputFunction(IOMUX_PINCM21,
        IOMUX_PINCM21_PF_SPI0_POCI); /* PA10 MISO */
    DL_GPIO_initPeripheralOutputFunction(IOMUX_PINCM22,
        IOMUX_PINCM22_PF_SPI0_SCLK); /* PA11 SCLK */
    DL_GPIO_initPeripheralInputFunctionFeatures(IOMUX_PINCM1,
        IOMUX_PINCM1_PF_I2C0_SDA, DL_GPIO_INVERSION_DISABLE,
        DL_GPIO_RESISTOR_NONE, DL_GPIO_HYSTERESIS_DISABLE,
        DL_GPIO_WAKEUP_DISABLE);
    DL_GPIO_initPeripheralInputFunctionFeatures(IOMUX_PINCM2,
        IOMUX_PINCM2_PF_I2C0_SCL, DL_GPIO_INVERSION_DISABLE,
        DL_GPIO_RESISTOR_NONE, DL_GPIO_HYSTERESIS_DISABLE,
        DL_GPIO_WAKEUP_DISABLE);
    DL_GPIO_enableHiZ(IOMUX_PINCM1);
    DL_GPIO_enableHiZ(IOMUX_PINCM2);

    const DL_SPI_ClockConfig clock = {
        .clockSel = DL_SPI_CLOCK_BUSCLK,
        .divideRatio = DL_SPI_CLOCK_DIVIDE_RATIO_1,
    };
    const DL_SPI_Config spi = {
        .mode = DL_SPI_MODE_CONTROLLER,
        .frameFormat = DL_SPI_FRAME_FORMAT_MOTO3_POL1_PHA1,
        .parity = DL_SPI_PARITY_NONE,
        .dataSize = DL_SPI_DATA_SIZE_8,
        .bitOrder = DL_SPI_BIT_ORDER_MSB_FIRST,
        .chipSelectPin = DL_SPI_CHIP_SELECT_NONE,
    };
    DL_SPI_setClockConfig(CB_SPI, &clock);
    DL_SPI_init(CB_SPI, &spi);
    DL_SPI_setBitRateSerialClockDivider(CB_SPI,
        CB_CPU_HZ / (2u * CB_SPI_HZ) - 1u);
    DL_SPI_enable(CB_SPI);

    /* IRQs stay disabled until all FreeRTOS objects exist. */
    NVIC_DisableIRQ(I2C0_INT_IRQn);
    NVIC_DisableIRQ(CB_BRIDGE_TIMER_IRQ);
}

void cb_board_start_irqs(void)
{
    NVIC_SetPriority(I2C0_INT_IRQn, 2u);
    NVIC_SetPriority(CB_BRIDGE_TIMER_IRQ, 2u);
    NVIC_ClearPendingIRQ(I2C0_INT_IRQn);
    NVIC_ClearPendingIRQ(CB_BRIDGE_TIMER_IRQ);
    NVIC_EnableIRQ(I2C0_INT_IRQn);
    NVIC_EnableIRQ(CB_BRIDGE_TIMER_IRQ);
}

void I2C0_IRQHandler(void)
{
    cb_i2c_target_irq();
}

uint32_t cb_board_reset_cause(void) { return reset_cause; }

void cb_delay_ms(uint32_t milliseconds)
{
    /* Round up and cover the current tick phase. */
    vTaskDelay(pdMS_TO_TICKS(milliseconds) + 1u);
}

uint32_t cb_time_ms(void)
{
    return (uint32_t) xTaskGetTickCount(); /* configTICK_RATE_HZ=1000. */
}

void cb_assert_failed(const char *file, int line)
{
    /* Inspect these arguments in the debugger. A running IWDT resets us. */
    (void) file;
    (void) line;
    __disable_irq();
    for (;;) { __NOP(); }
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void) task;
    cb_assert_failed(name, 0);
}

void vApplicationGetIdleTaskMemory(StaticTask_t **tcb, StackType_t **stack,
    configSTACK_DEPTH_TYPE *depth)
{
    static StaticTask_t idle_tcb;
    static StackType_t idle_stack[configMINIMAL_STACK_SIZE];
    *tcb = &idle_tcb;
    *stack = idle_stack;
    *depth = configMINIMAL_STACK_SIZE;
}
