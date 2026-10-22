#include "wrapper/hal/board_hal.h"
#include "wrapper/hal/i2c_target.h"
#include "config/board_config.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

typedef struct {
    GPTIMER_Regs *timer;
    IRQn_Type irq;
    StaticSemaphore_t completion_storage;
    SemaphoreHandle_t completion;
} timer_delay_t;

/* The board owns one timer instance; the bridge handle carries this context. */
static timer_delay_t bridge_delay;

static bool timer_init(void *context)
{
    timer_delay_t *delay = context;
    delay->completion = xSemaphoreCreateBinaryStatic(&delay->completion_storage);
    const DL_TimerG_ClockConfig clock = {
        .clockSel = DL_TIMER_CLOCK_BUSCLK,
        .divideRatio = DL_TIMER_CLOCK_DIVIDE_1,
        .prescale = 31u, /* 32MHz /32 = 1MHz. */
    };
    const DL_TimerG_TimerConfig timer = {
        .timerMode = DL_TIMER_TIMER_MODE_ONE_SHOT,
        .period = 11999u,
        .startTimer = DL_TIMER_STOP,
        .genIntermInt = DL_TIMER_INTERM_INT_DISABLED,
        .counterVal = 0u,
    };
    DL_TimerG_setClockConfig(delay->timer, &clock);
    DL_TimerG_initTimerMode(delay->timer, &timer);
    DL_TimerG_enableClock(delay->timer);
    DL_TimerG_enableInterrupt(delay->timer, DL_TIMERG_INTERRUPT_ZERO_EVENT);
    return delay->completion != NULL;
}

static bool timer_wait(void *context, uint32_t milliseconds)
{
    timer_delay_t *delay = context;
    if (delay->completion == NULL || milliseconds == 0u || milliseconds > 65u) {
        return false;
    }
    taskENTER_CRITICAL();
    DL_TimerG_stopCounter(delay->timer);
    DL_TimerG_clearInterruptStatus(delay->timer, DL_TIMERG_INTERRUPT_ZERO_EVENT);
    NVIC_ClearPendingIRQ(delay->irq);
    (void) xSemaphoreTake(delay->completion, 0u);
    DL_TimerG_setLoadValue(delay->timer, milliseconds * 1000u - 1u);
    DL_TimerG_setTimerCount(delay->timer, milliseconds * 1000u - 1u);
    DL_TimerG_startCounter(delay->timer);
    taskEXIT_CRITICAL();

    bool done = xSemaphoreTake(delay->completion,
        pdMS_TO_TICKS(milliseconds + 50u) + 1u) == pdTRUE;
    taskENTER_CRITICAL();
    DL_TimerG_stopCounter(delay->timer);
    DL_TimerG_clearInterruptStatus(delay->timer, DL_TIMERG_INTERRUPT_ZERO_EVENT);
    NVIC_ClearPendingIRQ(delay->irq);
    taskEXIT_CRITICAL();
    return done;
}

static void set_enable(void *unused, bool enabled)
{
    (void) unused;
    if (enabled) { DL_GPIO_setPins(CB_GPIO, CB_BRIDGE_EN_PIN); }
    else { DL_GPIO_clearPins(CB_GPIO, CB_BRIDGE_EN_PIN); }
}

static bool bus_idle(void *unused)
{
    (void) unused;
    return cb_i2c_target_is_idle();
}

cb_bridge_handle_t *cb_board_bridge_handle(void)
{
    static cb_bridge_handle_t handle = {
        .context = &bridge_delay, .init = timer_init, .wait_ms = timer_wait,
        .set_enable = set_enable, .bus_idle = bus_idle,
    };
    bridge_delay.timer = CB_BRIDGE_TIMER;
    bridge_delay.irq = CB_BRIDGE_TIMER_IRQ;
    return &handle;
}

void TIMG0_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;
    if (DL_TimerG_getPendingInterrupt(bridge_delay.timer) == DL_TIMERG_IIDX_ZERO) {
        DL_TimerG_stopCounter(bridge_delay.timer);
        if (bridge_delay.completion != NULL) {
            xSemaphoreGiveFromISR(bridge_delay.completion, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}
