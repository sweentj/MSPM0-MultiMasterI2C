# PTX30W Windows I2C assembly test

Status: bench-validation starter, not yet qualified on a physical PTX30W or Windows station.

The test exercises the PTX30W host interface without changing OEM parameters,
firmware, or charging settings. It is an I2C communication test, not complete
verification of every solder joint or of NFC power transfer.

## Cable and fixture

The proposed C232HD-DDHSP-0 is marketed as USB-to-UART, but contains an FT232H.
Use its MPSSE interface through the D2XX driver, not a COM-port terminal or pyserial.
PyFtdi's pinout explicitly documents this cable's MPSSE mapping. If purchasing a
new cable, FTDI's C232HM-DDHSL-0 is explicitly sold for SPI/I2C/JTAG and is shorter.

| Cable wire | FT232H pin/function in I2C mode | Board connection |
| --- | --- | --- |
| Orange | ADBUS0 / SCL | PTX30W SCL (D1) |
| Yellow + green, joined together | ADBUS1 SDA output + ADBUS2 SDA input | PTX30W SDA (D3) |
| Black | Ground | Board GND / PTX30W VS |
| Red | Cable power OUTPUT | Leave disconnected for this externally powered fixture |
| Other wires | Unused | Leave disconnected |

- Pull up SCL and SDA to the board's PTX30W VDMCU rail (3.3 V for the C2 part).
  Check whether the board already has pull-ups. About 4.7 kohm is a starting value
  for 100 kHz, subject to measured rise time and cable capacitance.
- Power the board through its intended battery/power input using the approved
  voltage and startup circuit. The source and limits depend on your board.
  Do not connect the red cable output to the C2's VDMCU output.
- Use the board button to exit shipping mode according to the board's procedure.
  Renesas's SDK example describes holding the SM button at least five seconds.
  Verify VDMCU is approximately 3.3 V before connecting/running I2C.
- Avoid driving an unpowered board. Keep any other I2C master inactive and pins
  high impedance. Do not connect an NFC power transmitter for this test.
- A keyed fixture/adapter is preferable to loose individual wires at the factory.

## Windows setup

1. Install 64-bit Python 3.10 or later on the test PC.
2. Install FTDI's Windows D2XX/CDM driver. Keep this driver; do not replace it with
   Zadig/WinUSB for this script. Close applications using the cable's COM port.
3. Download the Windows libMPSSE package from FTDI. Copy the **x64**
   `libmpsse.dll` beside `ptx30w_test.py`. Use the matching vendor-supplied
   dependencies/runtime if the package requires them. No pip packages are needed.
4. Check the package's `libmpsse_i2c.h` before qualification: this binding uses the
   Windows 1.0.x extended `ChannelConfig` layout with ClockRate (DWORD),
   LatencyTimer (UCHAR), Options (DWORD), Pin (DWORD), currentPinState (USHORT),
   natural alignment, size 20. This layout was inspected in FTDI's 1.0.4 header;
   the current downloadable DLL itself was not available for local validation.
   Keep the exact qualified DLL version with the fixture.
5. Open a terminal in this folder and enumerate the cable:

```powershell
py -3 ptx30w_test.py --list
```

Power and wake the board, then run:

```powershell
py -3 ptx30w_test.py --board-id NFC-001
```

If multiple adapters are connected, add `--serial` with the **FTDI cable serial**
from `--list`. This is different from the PCB's `--board-id`.

```powershell
py -3 ptx30w_test.py --serial FT123456 --board-id NFC-001
```

The script uses 100 kHz and 7-bit target address 0x4B. A changed OEM I2C address
can be selected using `--address 0xNN`. No address scan is performed.

## Packet and acceptance criteria

This directly implements RSS, the device-information read at the host protocol
layer; the Renesas C SDK is not needed on the PC. With CRC disabled:

```text
START -> address 0x4B WRITE -> 00 02 20 15
REPEATED START -> address 0x4B READ -> read 24 bytes -> final NACK -> STOP

Expected response:
00 16 20 00 HH 14 9F [16 die-information bytes] OO
```

The 21-byte RSS payload is ACK/NAK(1), hardware(1), firmware(2), die information(16),
OEM valid(1). LEN includes FCB + payload, so it is 22 (0x0016), and the complete
read is 24 bytes. Firmware 5279 is 0x149F, encoded MSB first under the datasheet's
general multi-byte rule. HH is hardware revision; OO is 0 or 1.

**Qualification point:** datasheet Rev.1.02 Figure 33 contains inconsistent
length labels (`N=0x14`, `LEN=0x15`) despite showing the OEM flag. The script uses
the field sizes in Table 18 and the LEN definition in section 4.8.3.1, requesting
`N=0x15`. Verify the 24-byte response, header length and firmware byte order on a
known-good C2 using a logic analyzer and/or comparison with Renesas's SDK before
releasing this script. Do not loosen framing checks just to make a board pass.

The script requires 20 consistent decoded responses, a zero HIP ACK/NAK byte,
valid framing, OEM-valid equal to 0 or 1, and firmware 5279 by default. The first
address NACK can be retried immediately for standby wake; subsequent failures
fail the test. Windows scheduling is not real-time: qualify the retry timing
(within 100 ms) on the actual station. Pressing the SM button exits shipping mode;
it does not prevent subsequent standby.

- Exit 0 / PASS: the specified I2C communication checks passed.
- Exit 1 / FAIL: communication, expected identity, framing, consistency, adapter,
  or logging failure. This is a test failure and may be a fixture/power issue;
  it is not automatic proof the PCB must be scrapped.
- Exit 2 / REVIEW: stable responses with firmware=0 and OEM-valid=0; refer to
  engineering for initialization diagnosis. It is not a production PASS.

OEM-valid=0 alone is not an assembly defect. Do not program OEM parameters solely
to obtain a pass. If a batch is meant to be configured, add `--expected-oem 1`.
After validating the hardware revision on known-good units, add `--expected-hw`
with that approved byte. Firmware can be selected with `--expected-fw` for an
intentionally updated batch; zero is not allowed as a passing firmware target.

Each run produces a JSON file under `logs/` with UTC timestamp, PCB ID, adapter
identity, test settings, raw successful transfers, decoded information, and result.
The die-information bytes are recorded as raw identification data; this script
does not assume they constitute a documented globally unique serial number.

## Before handing to the manufacturer

Qualify with a known-good board, disconnected SDA, disconnected SCL, unpowered
board, wrong target address, and the intended shipping-mode procedure. Verify
the scope waveform has open-drain signaling, appropriate rise times, repeated
START, correct byte count and final NACK. Confirm logs and exit codes on Windows.
Run enough consecutive boards/power cycles to establish fixture reliability.

PASS covers functioning host communication and stable identification. It does
not prove RF1/RF2, antenna matching, charging current, NTC, GPOs, IRQ, every power
connection, or all hidden solder joints. For a broader manufacturing functional
test, add a controlled NFC transmitter/load test with measured harvested voltage
and/or charge current and defined limits. Use inspection/X-ray as appropriate
for solder joints that functional tests do not exercise.

## References

- [FTDI C232HD-DDHSP-0](https://ftdichip.com/products/c232hd-ddhsp-0/)
- [FTDI C232HM-DDHSL-0](https://ftdichip.com/products/c232hm-ddhsl-0-2/)
- [C232HD MPSSE pin mapping](https://eblot.github.io/pyftdi/pinout.html)
- [Windows D2XX drivers](https://ftdichip.com/drivers/d2xx-drivers/)
- [FTDI libMPSSE Windows package](https://ftdichip.com/software-examples/mpsse-projects/libmpsse-i2c-examples/)
- [FTDI AN_177 library guide](https://ftdichip.com/wp-content/uploads/2020/08/AN_177_User_Guide_For_LibMPSSE-I2C.pdf)
- [FTDI header inspected, mirrored with an FTDI library distribution](https://github.com/DRNadler/MMC5983MA_CompassTest/blob/a41f1964cd08998c10f6893ca825b7fce4d3b2fb/FT232H/LibMPSSE_1.0.4/Windows/include/libmpsse_i2c.h)
- [Renesas PTX30W datasheet Rev.1.02](https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/6468/REN_ptx30w-datasheet.pdf): Table 18; sections 4.8.3.1, 4.8.3.6.2 and 4.8.4; Table 25.
- [Renesas SDK initialization example](https://community.renesas.com/wireles-connectivity/f/nfc/35034/nfc-for-charging-ptx30w-ptx130w/125381)
