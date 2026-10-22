# Conductivity board: small FreeRTOS example

This is a separate firmware example for MSPM0L1116 in the 24-pin RGE package,
AD7124-4, DAC60501, and an EN-controlled PCA9615. The host is the I2C
controller; this board is a target at address `0x32`. It does not use the
repository's multi-controller driver or the Apollo3 packet sender.

Start with [PORTING.md](PORTING.md) when moving the source into your existing
project. [PROTOCOL.md](PROTOCOL.md) describes every host command and response.

## Build and try it

Host tests require a C11 compiler and Make:

```sh
cd examples/conductivity_board
make test
```

Firmware requires MSPM0 SDK 2.11.00.07 and GNU Arm Embedded on `PATH`:

```sh
make firmware SDK=/path/to/mspm0_sdk_2_11_00_07
```

If the compiler is elsewhere, add `ARM_PREFIX=/path/to/bin/arm-none-eabi-`.
An ELF, Intel HEX, and map file are written to `build/firmware-0-0/`.
[Dependency versions](project/DEPENDENCIES.md) and the source list are explicit;
the build does not download anything.

The default hardware build returns `CB_NOT_CONFIGURED` for a measurement until
the ADC input/reference profile is confirmed. This does not prevent status,
settings, timekeeping, or host communication from working. For an explicit
synthetic sensor backend, build:

```sh
make firmware SDK=/path/to/mspm0_sdk_2_11_00_07 STUBS=1
```

This produces `build/firmware-1-0/`. `GET_STATUS` identifies stub mode. It still
uses the real MCU, I2C, bridge timer, RTC, watchdog, and flash; only sensor
acquisition is replaced. It is not a PC simulator.

After verifying the analog profile and DAC output limits, enable real sampling:

```sh
make firmware SDK=/path/to/mspm0_sdk_2_11_00_07 PROFILE_CONFIRMED=1
```

## Read the code in this order

1. `src/main.c`: board initialization and scheduler startup.
2. `src/app/app.c`: static tasks and typed queues.
3. `src/app/comms_task.c`: command dispatch and retained results.
4. `src/app/conductivity_task.c`, then `sensing_task.c`: measurement workflow.
5. `src/wrapper/hal/`: small device drivers and MCU operations.

`config/` contains choices you are likely to change. `product/` contains the
wire protocol, settings serialization, journal, and conductivity hooks.
`app/test/` contains the explicitly enabled fake sensor. Tests and their fake
hardware/RTOS headers are excluded from firmware builds.

## The five tasks

| Task | Owns | Work |
| --- | --- | --- |
| Comms | I2C target, bridge, current settings | Route commands, publish replies, retain results |
| Conductivity | Measurement workflow | Prepare hook, request sensing, finish hook |
| Sensing | SPI, ADC, DAC | Initialize devices, configure, acquire raw code, power down |
| Memory | Two reserved flash pages | Load settings at boot and save on command |
| Watchdog | IWDT | Feed only while other tasks make progress |

Queues copy settings into each measurement/save request. Changing the current
configuration cannot change an operation already in progress. One measurement
and one save may be outstanding. Additional requests report busy or queue full.
Only comms modifies current settings and the published host reply.

The conductivity hooks intentionally contain no excitation algorithm,
temperature compensation, calibration calculation, or conversion to conductivity
units. Successful acquisition returns a raw ADC code. Each real request resets
and identifies the ADC again to recover cleanly from an earlier sensor power
loss. Driver retries and timeouts are bounded.

## Wake and bridge timing

Your existing GPIO wake handler clears its flag and calls:

```c
comms_wake_from_isr();
```

Comms acquires the bridge at startup and after wake. EN is PA18; VDD(B) is not
switched. `init_pca9615()` binds a handle containing the hardware timer and its
delay callback. `acquire_bridge()` asserts EN, starts a 12 ms TIMG0 one-shot,
and blocks on a dedicated static semaphore. Other tasks and IRQs continue.
The timer ISR gives that semaphore and returns. A timeout disarms the timer
and prevents a late event from satisfying a later acquisition.

The 12 ms guard is conservative. NXP's approximately 11 ms startup sequence
relates to power-up/insertion; EN-only reconnection also requires bus idle/STOP.
There is no READY pin on PCA9615. The host must allow wake/acquisition time
and retry an address NACK before starting a command.

After two seconds without I2C traffic, with accepted work complete, comms
deasserts EN on an idle bus. `END_SESSION` acknowledges normally and allows
the same quiet interval so its reply can be read. The next session requires
your external wake mechanism. A stalled/held-low bus keeps EN asserted.

## Memory and timing choices

All RTOS objects use static allocation; the software timer service and heap
are disabled. Tickless idle uses the standard SysTick port in SLEEP0. Deep
STOP/STANDBY, RTC-based kernel timing, and their clock-restoration policy are
board integration work, not enabled by this example.

The RTC defaults to LFOSC and reports time invalid until `SET_TIME`. There is
no assumed backup supply or guaranteed wall-clock accuracy. An optional daily
alarm API and ISR callback are in `rtc.h`.

The independent watchdog is nominally eight seconds. Task heartbeats have a
four-second deadline. Idle tasks check their queues every 250 ms, so an idle
queue is healthy; a stalled task eventually stops watchdog refreshes. Stack
overflow and invariant failures stop execution for the debugger/watchdog.

Flash stores configuration/calibration, not a measurement log. Two 1 KB pages
in bank 1 contain versioned, CRC-protected records; the commit word is written
last. All executable sections, including ISRs, are constrained to bank 0.
The linker reserves a separate 1 KB interrupt stack and rejects RAM overflow.
See PORTING.md before changing the linker or enabling flash bank swap.

## Verification and bench sequence

Host tests cover packet validation, settings encoding, ADC/DAC SPI frames,
bridge errors, interrupted journal writes, command ownership, and I2C
STOP/overflow/response-snapshot races. Test fakes do not establish
electrical timing or analog performance. Firmware is also compiled and fully
linked with the real SDK kernel, startup, and DriverLib sources.

On the board, check these in order:

1. Connect the debugger and run the scheduler; inspect all five tasks.
2. Wake the board and exchange `GET_STATUS` commands.
3. Measure EN timing and active/idle current, including the external wake path.
4. Verify ADC ID, DAC output, SPI modes, and known-input ADC counts.
5. Exercise complete measurement requests and deliberate timeouts/NACKs.
6. Save settings, power-cycle, and interrupt a save to check recovery.
7. Suspend a task to verify watchdog reset, then measure stack high-water marks
   under actual sensor and host traffic.

No bench measurements or on-device FreeRTOS runtime tests have been performed
by this repository change.
