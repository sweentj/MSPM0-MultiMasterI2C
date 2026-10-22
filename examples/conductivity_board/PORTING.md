# Moving this example into your project

The boundaries are ordinary C headers. You can move the application and device
drivers without adopting this example's startup/build system.

## What to move first

| Files | What to adapt |
| --- | --- |
| `src/product/` | Settings, command IDs, raw measurement hooks |
| `src/wrapper/hal/ad7124.*`, `dac60501.*`, `pca9615.*` | Keep drivers; supply the board HAL callbacks |
| `src/app/` | Move all five tasks together; keep queue ownership |
| `src/wrapper/hal/board_hal.h` | Implement these operations using your existing board code |
| `src/wrapper/hal/i2c_target.*` | Reuse target implementation or preserve its command/response contract |
| `src/config/` | Merge constants and kernel options into your project |
| `project/mspm0l1116.lds` | Carry over flash reservations and execution policy |

Do not compile two startup files, two FreeRTOS ports, two SysTick handlers, or
two owners of I2C0/TIMG0. Use your existing startup and scheduler if present.
This example's `main.c` is a reference, not a second application entry point.

## Pin and peripheral assignments

The exact MCU/package baseline is MSPM0L1116SRGER, 24-pin VQFN/RGE.

| Signal | MCU port | Configuration |
| --- | --- | --- |
| SPI MOSI/PICO | PA9 | SPI0 PICO |
| SPI MISO/POCI | PA10 | SPI0 POCI |
| SPI clock | PA11 | SPI0 SCLK |
| ADC chip select | PA25 | GPIO, active low, initially high |
| DAC SYNC | PA26 | GPIO, active low, initially high |
| I2C SDA | PA0 | I2C0 SDA, external pull-up |
| I2C SCL | PA1 | I2C0 SCL, external pull-up |
| PCA9615 EN | PA18 | GPIO, initially low |
| SWDIO | PA19 | Preserve debug function |
| SWCLK | PA20 | Preserve debug function |

The request's debug pins were reversed. PA25/PA26 use software-controlled
selects. Both selects are high before changing SPI configuration. ADC uses
mode 3, DAC uses mode 2; both use 8-bit MSB-first transfers at 1 MHz.
Keep CS low across the command and all associated data bytes.

Board initialization in `board.c` is the authoritative configuration for the
Makefile build. If you replace it with generated SysConfig code, preserve its
safe initial levels and peripheral clocks. Do not also call a generated
initializer that resets an already-configured peripheral.

`src/config/board.syscfg` is a pin-planning companion, excluded from the
firmware build. Its property names were checked against SDK metadata and its
JavaScript syntax was checked; it has not been run through the SysConfig GUI
or generator. Review any generated output before using it in place of board.c.

## Your wake GPIO

The existing GPIO ISR remains yours. After acknowledging its interrupt, call
`comms_wake_from_isr()`. Enable that ISR only after `cb_app_init()` and after
the scheduler starts. Use the FreeRTOS-compatible interrupt priority policy
of your selected port. This example uses NVIC priority 2 for I2C and TIMG0.

The host must wait for acquisition and retry a NACK before its first command.
Do not expect the module to receive I2C while EN is low. No host wake GPIO
number or electrical handshake is invented here.

## Sensor profile

Before enabling `CB_SENSOR_PROFILE_CONFIRMED`, review:

- ADC analog input pair, reference selection, buffers, gain and filter.
- DAC supply, reference/gain, permissible output voltage and excitation limits.
- Conversion settling time and the configured timeout.
- Product-specific prepare/finish operations in `conductivity_hooks.c`.

The provided profile selects setup 0/channel 0, AIN0/AIN1, gain 1, bipolar
conversion with buffered inputs and internal reference. These are editable
bench defaults, not a claim about the connected analog circuitry. Only one
ADC channel/setup is supported initially. The driver identifies known
AD7124-4 device IDs `0x04`, `0x06`, and `0x07` and rejects the AD7124-8.

DAC codes are 0..4095. The driver left-aligns them in the 16-bit data register
and uses nominal 2.5 V full scale. It cannot read DAC registers through this
three-wire SPI connection, so an ACK/status does not establish analog output
correctness. Measure the output before running a sensor sequence.

`CB_USE_SENSOR_STUBS=1` explicitly substitutes synthetic samples and bypasses
product hooks. Keep this disabled for real acquisition. Sensing owns SPI;
other tasks must request its work instead of calling the drivers concurrently.

## Kernel and timing

The standalone build uses FreeRTOS 11.2.0's GCC ARM_CM0 port, static allocation,
32-bit ticks at 1 kHz, task notifications, queues, and binary semaphores.
Merge rather than blindly replace an existing FreeRTOSConfig.h. In particular,
the modern kernel rejects defining both tick-width macros.

`cb_time_ms()` assumes the example's 1 kHz tick. Adapt it if your kernel tick
rate differs. TIMG0 has a 1 MHz counter from 32 MHz BUSCLK divided by 32.
Changing clocks requires changing the SPI divider, timer configuration,
FreeRTOS CPU clock, and flash wait states together.
If you select another timer, also rename its IRQ handler and update the IRQ
alias; the supplied instance is `TIMG0_IRQHandler`.

The 12 ms bridge wait uses a dedicated semaphore, not the notification used
by comms. IRQ handlers service one hardware event and contain no draining
loops. All device polling and flash waits run in tasks with deadlines.

Current sleep is SLEEP0 with standard tick suppression. If you use deep
sleep, provide a kernel timebase that survives it and restore functional
clocks before accepting 400 kHz I2C. Do not assume standard SysTick tickless
idle supplies that deeper power policy.

Task stacks start at 256 words (watchdog 128); these are initial allocations.
Measure `uxTaskGetStackHighWaterMark()` with your actual drivers and ISR load.
The watchdog's health deadline must exceed every legitimate operation; its
hardware timeout must exceed that deadline. Release builds should decide
whether IWDT continues counting while the debugger halts the CPU.

## Flash reservations

Use the L1116 memory map, not a contiguous generic 64 KB allocation:

| Region | Address |
| --- | --- |
| Application and vector table, bank 0 | `0x00000000..0x00007FFF` |
| Bank 1 | `0x00010000..0x00017FFF` |
| Settings slot A | `0x00017800..0x00017BFF` |
| Settings slot B | `0x00017C00..0x00017FFF` |

TI's family datasheet Table 8-5 is the reference. The SDK's default L1116
linker describes a contiguous allocation; this example instead constrains
all code to bank 0 and uses only the two explicit bank 1 pages for storage.
Do not enable bank swap without revisiting address/protection handling.

The flash backend issues asynchronous commands and waits from the memory
task. It never erases a sector containing executable code. Blank status is
queried with BLANKVERIFY, not inferred from an erased byte value. Journal
scans use the uncorrected flash alias so torn ECC does not trigger a fault;
CRC/commit validation rejects incomplete records. A command timeout latches
a flash fault and prevents issuing further commands into a potentially busy
controller. Read failures are not treated as permission to erase valid data.

Each save erases one 1 KB page. This is appropriate for occasional settings
updates, not continuous sample logging. Add a separate retention/wear policy
before using it as a logger. Flashing tools can erase stored settings; select
their preserve-region/erase behavior deliberately.

## Build integration

The Makefile lists every application, DriverLib, FreeRTOS, and startup source
used by the tested GNU build. Import this directory as an existing Makefile
project in your IDE, or use that source list when merging into your CCS
project. Debug the generated ELF with the MSPM0L1116 target and your probe.
The GNU build does not require running SysConfig.

`project/conductivity_board_gcc.projectspec` is also supplied as a CCS import
template using linked source files. Its XML is validated, but import/build
inside CCS has not been exercised. The Makefile is the verified build path.
Changes to those linked sources change this checkout. The template selects
GNU and disables automatic SysConfig generation to avoid a second initializer.

For a TI Arm Clang project, use that compiler's matching FreeRTOS ARM_CM0
port/startup/linker syntax. Do not use the GCC port assembly with TI Clang.
Reserve the same flash pages and MSP stack in the converted linker file.

## Primary references

- [MSPM0L111x datasheet](https://www.ti.com/lit/ds/symlink/mspm0l1117.pdf)
- [MSPM0 L-Series reference manual](https://www.ti.com/lit/pdf/slau847)
- [PCA9615 datasheet](https://www.nxp.com/docs/en/data-sheet/PCA9615.pdf)
- [AD7124-4 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/ad7124-4.pdf)
- [DAC60501 datasheet](https://www.ti.com/lit/ds/symlink/dac60501.pdf)
