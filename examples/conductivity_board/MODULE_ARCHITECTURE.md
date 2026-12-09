# Sensor module firmware architecture

**Proposed for team review · 7 December 2026**

**Scope** Temperature/pressure, conductivity, pH and turbidity modules using FreeRTOS on the MSPM0L1117. Conductivity is the first integration case. Firmware, host software, electrical and test engineers should review the contracts below together.

## Proposed decision

Use two product tasks across the family. Communications owns the host connection. Application owns the instrument state. Each build links one sensor implementation. For conductivity, that implementation owns the excitation timer, drive pins and acquisition sequence as a unit. This keeps an electrode phase change and its corresponding conversion under one timing authority.

The local bring-up example uses five tasks on an MSPM0L1116, an AD7124-4 ADC, a DAC60501 DAC and a PCA9615 bridge. It supplies reusable drivers, protocol tests and storage recovery logic. Confirm the L1117 package, timer-output pin routing, wake signal, analog circuit and production host protocol before adopting board settings. The L1117 has 16 KB SRAM and 128 KB flash. Recheck the linker layout and reserved pages for that device. [Bring-up design](README.md) · [Porting notes](PORTING.md) · [TI device details](https://www.ti.com/product/MSPM0L1117)

## Execution and ownership

The [firmware state machines](STATE_MACHINES.md) show how the two tasks, conductivity driver and shared flash payload slot respond to events.

| Context | Owns | Wakes or runs for |
| --- | --- | --- |
| I²C peripheral and ISR | Active RX transfer, FIFO service and a stable view of the current TX reply | Bus events. Receive into transport storage or a reserved flash payload slot. Seal the transfer at the agreed boundary and report overflow. |
| Communications task | Wake/bridge session, frame validation and encoding, flash slot reservation and published host reply | Wake event, complete frame, application reply or session deadline. Send typed commands to application. Serve host polls from published state. |
| Application task | All flash reads and writes, active settings, measurements, results and operation deadlines | Command, driver completion or deadline. Serialize flash commands with settings saves and return completion status to communications. |
| Conductivity timer and driver | Drive phases, cycle count, conversion coordination and return to the electrical idle state | Timer compare or peripheral event for each timed transition. Notify application of block completion, stop or fault. SPI access to the ADC and DAC is serialized by the driver in task context. |

Use small static queues for ordered messages and a task notification when a single owner only needs a wake-up. Keep completion state until consumed so a full command queue cannot discard the only indication that an operation finished. Give communications sufficient priority for the measured host deadline, bound work per dispatch, and check that application still progresses under continuous polling. Size stacks and queues from the link map, stack high-water measurements and worst-case traffic, including the interrupt stack. [FreeRTOS task notifications](https://freertos.org/Documentation/02-Kernel/02-Kernel-features/03-Direct-to-task-notifications/04-As-event-group)

## Host exchange and buffer lifetime

The bring-up contract allows a complete write ending in STOP, a separate read and one outstanding host command. For short control messages, keep raw frames private to the transport. The example copies each frame of up to 32 bytes before reusing the ISR buffer. Communications decodes the frame, queues a typed command and publishes the resulting reply atomically with respect to the ISR. Each host read gets a stable snapshot. The production design uses the separate payload handoff below for bulk flash data. [Bring-up protocol](PROTOCOL.md) · [Existing snapshot implementation](src/wrapper/hal/i2c_target.c)

**Example exchange using the bring-up contract**

1. The host wakes the module, waits for bridge readiness and writes `START_MEASUREMENT` with a request ID, followed by STOP.
2. An immediate read can return a matching transient BUSY while the command awaits dispatch. After acceptance, the processed reply identifies the active measurement. Application captures its settings and starts acquisition.
3. The host polls `GET_RESULT` while acquisition proceeds. Communications serves a coherent response. Completion updates the retained measurement result, so a late completion cannot overwrite the reply to an unrelated command.
4. A second start during acquisition reports the active measurement. A full ingress queue yields the defined overload response. A lost reply to a mutating request is resolved by checking state before retrying.

Confirm frame boundary, repeated-START support, maximum clock stretch, first-byte deadline, retry policy and permitted outstanding commands with the production host owner. If it requires write/repeated-START/read, define which reply can be prepared by the read address phase. The example dispatches after STOP, so that host sequence would require changing the transport design.

### Bulk flash transfers

The host can request a read or write of up to **256 flash data bytes**. Assuming one outstanding flash operation, reserve one static 256-byte RAM slot per module. Keep the header and pollable status in separate storage so communications can answer polls while application owns the slot. Queue a descriptor by value containing the operation, flash address, payload length, request ID and slot ID. Use an internal length and byte count wide enough for 256 (for example, `uint16_t`). A full transfer requires room on the wire for the payload plus its header. Confirm the production length encoding with the host team.

| Request | Slot handoff and completion |
| --- | --- |
| Host writes flash | Transport reserves the free slot and receives the payload directly into it. At the frame boundary, communications checks the declared length, actual byte count and permitted address range. Successful enqueue transfers ownership to application. Application programs and verifies the data, returns completion status with the request ID, then relinquishes the slot. An I²C ACK confirms byte reception. The matching terminal status tells the host whether programming succeeded. |
| Host reads flash | Communications validates the address and length, reserves the slot and queues the descriptor. Application reads the requested bytes into the slot and hands it back with the request ID, length and status. On success, communications publishes the slot for readout. The ISR pins that immutable payload for the entire bus read. On error, publish the status alone. |

A second flash request while the slot is occupied gets BUSY. A truncated or oversized write, or a failed enqueue, releases the transport reservation once reception ends. Application receives only complete, accepted requests. Validate the entire address range against the module's readable or writable region before flash access, including requests that cross its upper boundary.

Keep a completed read available through the agreed host retry window. Release the slot only after that window closes and the last active bus read ends, including short or aborted reads. A host timeout during a flash operation leaves ownership with application until its driver has finished using the slot. For a lost write reply, the host checks the retained status for that request before retrying.

The proposed asynchronous read sequence is an address/length request ending in STOP, followed by status polls and a data read when ready. If the master requires an immediate repeated-START read, agree on pre-staged data or verify that worst-case application and flash latency fits the master's clock-stretch limit. The host team must confirm this sequence, the retry window and the full-length encoding before assigning production opcodes.

## Conductivity control and timing

| Internal operation | Proposed contract |
| --- | --- |
| `start_cycles(n)` | Accept positive counts in the documented range when idle. Count complete electrical cycles. Stop the timer at the final cycle boundary and signal completion after outputs are idle and the last required ADC result has been captured or timed out. |
| `start_continuous()` | Repeat the approved cycle until stop or fault. Define sample delivery cadence and overrun behavior for the selected acquisition mode. A start while active returns busy. |
| `stop()` | Idempotent. A normal stop finishes at the approved boundary within the agreed maximum latency. Report stopped only after the pins reach their defined idle levels. |
| Fault or timeout | Force the electrical fault state within its deadline, invalidate partial data and report the reason. Associate completions with a run ID so a late event cannot finish a subsequent run. |

Electrical and firmware owners should draw one cycle with actual pin levels, polarity changes, permitted DC imbalance, settling intervals, valid acquisition windows and idle levels at reset, normal stop and fault. Mark where a cycle counts as complete. Use timer outputs for edges if the pin mux permits it. If GPIO changes require a compare ISR, measure worst-case jitter with bus traffic and flash activity. The example already reserves TIMG0 for the bridge guard. Assign a compatible timer resource explicitly.

If the external AD7124-4 is retained, include its filter, output data rate and first-valid-conversion settling time in that drawing. Reading SPI at the intended phase only retrieves an available result. For phase-specific samples, establish which input interval contributed to the conversion, or specify how the analog front end demodulates the signal before conversion. Check with a known input and a scope before committing to the excitation rate. [AD7124-4 datasheet, operating modes and digital filter](https://www.analog.com/media/en/technical-documentation/data-sheets/ad7124-4.pdf)

## Reuse, persistence and power

- **Common code** implements the command lifecycle, status/error reporting, settings persistence, watchdog supervision and transport. Select the variant at build time. Let each variant describe its channels, units and supported operations. A temperature/pressure measurement can return two channels under one measurement ID. Keep electrode sequencing and conductivity calibration inside the conductivity implementation.
- **Settings and calibration** have a version and variant identity. Capture a settings snapshot when accepting a measurement or save. Reuse the two-slot journal with CRC and commit-last recovery. Complete a save only after verification. Keep the accepted save observable while flash is busy. If blocking flash calls exceed a command or stop deadline, advance the flash operation in bounded steps from application. A separate ADC worker remains an option for a blocking sensor driver. Verify flash-bank placement and maximum interrupt masking independently of task priorities. [Existing settings journal](src/product/settings_store.c)
- **Wake and sleep** depend on the board. The example uses external GPIO wake, enables its PCA9615 and allows a 12 ms guard before host access. With the bridge disabled the host has no I²C path to the MCU. Start with the example's SLEEP0 baseline. Select deeper sleep after measuring wake-to-first-reply time, retained clocks and current with the production bridge policy. Preserve watchdog supervision when consolidating tasks. An idle event loop can be healthy, while an active conversion or save must complete or fault by its deadline. [Board wake and power behavior](README.md)

## Review and acceptance

| Decision owner | Required input | Evidence for acceptance |
| --- | --- | --- |
| Host and firmware | Production transaction format, wake handshake, response and stretch limits | Logic-analyzer trace from wake through first reply, immediate poll, overlong write and back-to-back traffic. Every returned frame is internally consistent and attributable to the intended request. |
| Host, firmware and test | Flash length encoding, accessible ranges, first-byte timing and retry window | Round-trip known patterns at 1, 255 and 256 bytes. Reject an overlength or out-of-range write without altering flash. Poll during programming and verify final status. Interrupt a payload read, retry it and confirm identical data. Issue a second request while the slot is busy and verify the original completes intact. |
| Electrical and firmware | Conductivity phase table, valid conversion window, jitter, stop/fault latency and idle levels | Scope traces of drive pins, analog signal and ADC readiness/SPI, for one cycle, maximum finite run, continuous run, mid-cycle stop and ADC timeout. Repeat under maximum host traffic and permitted flash activity. |
| Firmware and test | Save/recovery behavior, task latency and SRAM margin | Interrupt power during erase, program and commit. Boot recovers a complete valid record. Run host polls during saves and acquisition. Record worst-case service latency and stack headroom. |
| Product and electrical | Idle current, energy per measurement and time to first valid reading | Current trace over a complete wake, measure, reply and sleep cycle with the intended host and bridge. |

Keep this note and the approved timing drawing in version control beside the firmware. Bring the host exchange and one annotated scope capture to design review. Record owner, numeric limit, measured value and disposition for each open item. Once agreed, link the wire contract and regression test from the decision. Run the same host conformance tests against conductivity and a second variant before generalizing the interface further.
