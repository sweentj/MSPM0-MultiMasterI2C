# Host protocol, version 1

The module is a 7-bit I2C target at `CB_I2C_ADDRESS` (`0x32` by default).
The host supplies SCL at up to 400 kHz. This protocol is independent of the
Apollo3 IOS example. There are no IOS register prefixes or trigger writes.

## Transactions

1. Wake the module using your existing GPIO mechanism; allow the bridge guard
   and address NACK retries.
2. Write one complete command followed by STOP.
3. In a separate transaction, read a response. Poll reads with a delay until
   version, opcode and request ID match and the command has been processed.
4. Finish that command before writing another one.

Do not use a write/repeated-START/read combined transaction: command execution
runs after STOP in the comms task. There is one published response slot, not a
reply queue. Multiple queued writes execute in order but later replies can
replace earlier ones; the supported host contract is one outstanding command.
The four-entry command queue absorbs short scheduling delays, not a command
burst protocol. Distinct commands are never intentionally overwritten.

Reading 32 bytes is convenient. Bytes after the declared response payload are
zero padding; longer reads also return zeros. Each read uses a stable snapshot
even if comms publishes another response in the middle of that read.

## Wire layout

Commands: `[version, opcode, request_id, payload_length, payload...]`.
Responses: `[version, opcode | 0x80, request_id, status, payload_length, payload...]`.

Version is 1; request IDs are host-selected bytes. Payload integers are
little endian. Lengths must be exact. C struct padding is never transmitted.
The maximum frame is 32 bytes. Application payloads are at most 27 bytes.

Production modules require host reads and writes of up to 256 flash data bytes.
This version implements the bring-up commands listed below. The proposed bulk
flash handoff, status polling and open wire-format decisions are documented in
the [module architecture](MODULE_ARCHITECTURE.md#bulk-flash-transfers).

Immediately after receiving a command, the ISR publishes a matching BUSY
response with no payload. Poll reads; do not resend a mutating command simply
because its task has not run yet. START_MEASUREMENT and SAVE_CONFIG have a
processed BUSY reply containing an operation ID; this is distinct from the
empty, transient BUSY reply. Initially use GET_STATUS until ready is set.

## Commands

| Opcode | Name | Write payload | Processed response payload |
| --- | --- | --- | --- |
| 1 | GET_STATUS | none | 10-byte status below |
| 2 | START_MEASUREMENT | none | 1-byte active measurement ID; status BUSY |
| 3 | GET_RESULT | none | Busy: active ID. Complete: ID + raw ADC u32 + sample number u32 |
| 4 | GET_CONFIG | none | 16-byte settings |
| 5 | SET_CONFIG | 16-byte settings | none |
| 6 | SAVE_CONFIG | none | 1-byte active save ID; status BUSY |
| 7 | GET_TIME | none | year u16, month, day, hour, minute, second, valid |
| 8 | SET_TIME | year u16, month, day, hour, minute, second | none |
| 9 | END_SESSION | none | none; normal quiet interval before disconnect |

START accepts one measurement at a time. If already busy, the reply contains
the existing measurement's ID rather than silently replacing its request.
GET_RESULT returns NOT_FOUND until a measurement is requested/completed, or
BUSY while one is running. A completed error is returned as its status with
the same result structure. The raw code is zero on an unsuccessful read.

SAVE_CONFIG copies current settings to the memory queue and returns without
waiting for flash. Poll GET_STATUS to observe its completion. SET_CONFIG only
changes RAM; it does not wear flash. Measurement and save requests each own a
copy, so subsequent SET_CONFIG calls do not alter accepted work.

## GET_STATUS payload

| Byte | Meaning |
| --- | --- |
| 0 | Flags: bit 0 ready, bit 1 measuring, bit 2 saving, bit 3 result exists |
| 1 | Active/last measurement request ID |
| 2 | Measurement status |
| 3 | Active/last save request ID |
| 4 | Save status, including initial journal-load status |
| 5 | 1 for synthetic sensor build, 0 for real sensor build |
| 6..9 | MCU reset cause, u32 little endian |

Ready means initialization/load completed. Missing/corrupt settings use
validated defaults and remain visible in the save/load status. Background
measurement/save completion updates retained state, not an unrelated reply.

## Settings payload

| Offset | Field | Width |
| --- | --- | --- |
| 0 | DAC code (0..4095) | u16 |
| 2 | Conversion timeout (1..2000 ms) | u16 |
| 4 | Periodic measurement interval, ms; zero disables | u32 |
| 8 | AD7124 channel 0 register, setup 0 only | u16 |
| 10 | AD7124 configuration 0 register | u16 |
| 12 | AD7124 filter 0 register (24-bit value) | u32 |

Register fields/reserved bits are validated. Periodic intervals must be zero
or at least the conversion timeout, and at most one day. Periodic acquisition
uses measurement ID zero and replaces the latest retained result; it is not a
sample log. Use GET_CONFIG to discover the active values.

## Status codes

`0 OK`, `1 BUSY`, `2 INVALID_ARGUMENT`, `3 TIMEOUT`, `4 IO_ERROR`,
`5 NOT_CONFIGURED`, `6 NOT_FOUND`, `7 CORRUPT`, `8 QUEUE_FULL`, `9 UNSUPPORTED`.

This is a bring-up protocol with no command replay cache or durable delivery
acknowledgement. Request IDs correlate operations, not an exactly-once
guarantee. If power fails or a reply is lost after a mutating command, query
current state before deciding whether to issue it again. There is no bus-level
CRC in this version.

## First bench exchange

Write `01 01 2A 00` followed by STOP: GET_STATUS, request ID 42.
Read 32 bytes separately. A processed ready reply begins
`01 81 2A 00 0A` followed by the 10-byte status. An immediate transient reply
may be `01 81 2A 01 00`; wait and read again.

After ready, write `01 02 2B 00` for measurement ID 43. Once its processed
BUSY reply is read, issue GET_RESULT with another request ID until complete.
The default hardware build reports NOT_CONFIGURED until its analog profile
is confirmed; the stub build returns a clearly marked synthetic sample.
