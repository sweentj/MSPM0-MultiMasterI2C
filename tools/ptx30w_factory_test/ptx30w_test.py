#!/usr/bin/env python3
"""PTX30W read-only I2C assembly test; Windows x64 + FTDI libMPSSE.

Bench qualification is required before factory release. See README.md.
No PTX30W reset, firmware, OEM, charging, or NVM writes are performed.
"""
import argparse
import ctypes as C
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import sys
import time

RSS_COMMAND = bytes.fromhex("00 02 20 15")
RSS_READ_SIZE = 24  # LEN(2) + FCB(1) + status payload(21)
START, STOP, BREAK_ON_NACK, NACK_LAST = 1, 2, 4, 8


class TestFailure(Exception):
    pass


class TransferFailure(TestFailure):
    def __init__(self, operation, status, transferred, requested):
        self.status = status
        self.transferred = transferred
        super().__init__(f"{operation}: FT_STATUS={status}, bytes={transferred}/{requested}")


class ChannelConfig(C.Structure):
    # Windows libMPSSE 1.0.x extended structure, natural alignment (20 bytes).
    _fields_ = [("ClockRate", C.c_uint32), ("LatencyTimer", C.c_uint8),
                ("Options", C.c_uint32), ("Pin", C.c_uint32),
                ("currentPinState", C.c_uint16)]


class ChannelInfo(C.Structure):
    _fields_ = [("Flags", C.c_uint32), ("Type", C.c_uint32),
                ("ID", C.c_uint32), ("LocId", C.c_uint32),
                ("SerialNumber", C.c_char * 16), ("Description", C.c_char * 64),
                ("ftHandle", C.c_void_p)]


def check(status, operation):
    if status:
        raise TestFailure(f"{operation}: FT_STATUS={status}")


class FtdiI2c:
    def __init__(self, dll_path):
        if sys.platform != "win32" or C.sizeof(C.c_void_p) != 8:
            raise TestFailure("Use 64-bit Python on Windows with the x64 FTDI DLL.")
        path = Path(dll_path).resolve()
        if not path.is_file():
            raise TestFailure(f"Missing FTDI library: {path}")
        self.directory = os.add_dll_directory(str(path.parent))
        self.handle = C.c_void_p()
        # libMPSSE exports C functions (cdecl); x64 Windows uses a unified ABI.
        self.dll = C.CDLL(str(path))
        signatures = {
            "I2C_GetNumChannels": [C.POINTER(C.c_uint32)],
            "I2C_GetChannelInfo": [C.c_uint32, C.POINTER(ChannelInfo)],
            "I2C_OpenChannel": [C.c_uint32, C.POINTER(C.c_void_p)],
            "I2C_InitChannel": [C.c_void_p, C.POINTER(ChannelConfig)],
            "I2C_CloseChannel": [C.c_void_p],
            "I2C_DeviceWrite": [C.c_void_p, C.c_uint8, C.c_uint32,
                                C.POINTER(C.c_uint8), C.POINTER(C.c_uint32), C.c_uint32],
            "I2C_DeviceRead": [C.c_void_p, C.c_uint8, C.c_uint32,
                               C.POINTER(C.c_uint8), C.POINTER(C.c_uint32), C.c_uint32],
        }
        for name, args in signatures.items():
            fn = getattr(self.dll, name)
            fn.argtypes, fn.restype = args, C.c_uint32
        # DLL initialization/cleanup is performed by the Windows loader.

    def channels(self):
        count = C.c_uint32()
        check(self.dll.I2C_GetNumChannels(C.byref(count)), "Enumerate FTDI")
        result = []
        for index in range(count.value):
            info = ChannelInfo()
            check(self.dll.I2C_GetChannelInfo(index, C.byref(info)), "FTDI channel info")
            result.append({"index": index, "type": info.Type,
                           "serial": info.SerialNumber.decode("ascii", errors="replace"),
                           "description": info.Description.decode("ascii", errors="replace")})
        return result

    def open(self, channel):
        check(self.dll.I2C_OpenChannel(channel, C.byref(self.handle)), "Open FTDI")
        # 100 kHz, 2 ms USB latency, three-phase clocking and Drive-Only-Zero.
        config = ChannelConfig(100000, 2, 0x0002, 0, 0)
        check(self.dll.I2C_InitChannel(self.handle, C.byref(config)), "Configure I2C")

    def exchange(self, address, command, read_size):
        out = (C.c_uint8 * len(command)).from_buffer_copy(command)
        transferred = C.c_uint32()
        status = self.dll.I2C_DeviceWrite(self.handle, address, len(command), out,
                                        C.byref(transferred), START | BREAK_ON_NACK)
        if status or transferred.value != len(command):
            raise TransferFailure("I2C write", status, transferred.value, len(command))
        data = (C.c_uint8 * read_size)()
        transferred = C.c_uint32()
        # No STOP after write: this START is a repeated START for the read.
        status = self.dll.I2C_DeviceRead(self.handle, address, read_size, data,
                                       C.byref(transferred), START | STOP | NACK_LAST)
        if status or transferred.value != read_size:
            raise TransferFailure("I2C read", status, transferred.value, read_size)
        return bytes(data)

    def close(self):
        try:
            if self.handle.value:
                check(self.dll.I2C_CloseChannel(self.handle), "Close FTDI")
                self.handle = C.c_void_p()
        finally:
            self.directory.close()


def decode_rss(raw):
    if len(raw) != RSS_READ_SIZE:
        raise TestFailure(f"Short response: {len(raw)} bytes")
    if int.from_bytes(raw[:2], "big") != 22 or raw[2] != 0x20:
        raise TestFailure(f"Unexpected RSS framing: {raw.hex(' ')}")
    if raw[3] != 0:
        raise TestFailure(f"PTX30W reports previous-command NAK 0x{raw[3]:02X}")
    if raw[23] not in (0, 1):
        raise TestFailure(f"Invalid OEM-valid flag: 0x{raw[23]:02X}")
    return {"hardware": raw[4], "firmware": int.from_bytes(raw[5:7], "big"),
            "die_info": raw[7:23].hex(), "oem_valid": raw[23]}


def run_reads(bus, args, report):
    baseline = None
    for index in range(args.reads):
        started = time.monotonic()
        try:
            raw = bus.exchange(args.address, RSS_COMMAND, RSS_READ_SIZE)
        except TransferFailure as exc:
            # Allow only the initial address NACK expected during standby wake.
            # FT_DEVICE_NOT_FOUND (2) is libMPSSE's address-NACK result.
            if index != 0 or exc.status != 2 or exc.transferred != 0:
                raise
            elapsed = time.monotonic() - started
            if elapsed >= 0.100:
                raise TestFailure("Initial NACK exceeded the 100 ms wake window; rerun with board awake")
            report["initial_wake_retry"] = True
            # Immediate retry; do not print, sleep, or reinitialize the USB cable here.
            raw = bus.exchange(args.address, RSS_COMMAND, RSS_READ_SIZE)
        report["responses"].append(raw.hex(" "))
        info = decode_rss(raw)
        if baseline is None:
            baseline = info
            report["device"] = info
        elif info != baseline:
            raise TestFailure(f"Device information changed on read {index + 1}")
        # Continuous reads keep the device active. No long inter-read delays.
    info = baseline
    if args.expected_hw is not None and info["hardware"] != args.expected_hw:
        raise TestFailure(f"Hardware {info['hardware']} != expected {args.expected_hw}")
    if args.expected_oem is not None and info["oem_valid"] != args.expected_oem:
        raise TestFailure(f"OEM-valid {info['oem_valid']} != expected {args.expected_oem}")
    if info["firmware"] == 0 and info["oem_valid"] == 0:
        return "REVIEW", "Stable I2C communication, but OEM setup/firmware requires engineering review", 2
    if info["firmware"] != args.expected_fw:
        raise TestFailure(f"Firmware {info['firmware']} (0x{info['firmware']:04X}) != expected {args.expected_fw}")
    return "PASS", "PTX30W I2C communication test passed; RF/charging not tested", 0


def number(value):
    return int(value, 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dll", default=str(Path(__file__).with_name("libmpsse.dll")))
    parser.add_argument("--list", action="store_true", help="List FTDI adapters without opening an I2C port")
    parser.add_argument("--serial", help="FTDI adapter serial number (required if more than one adapter)")
    parser.add_argument("--board-id", help="PCB serial/traceability ID; prompted if omitted")
    parser.add_argument("--address", type=number, default=0x4B, help="7-bit address, default 0x4B")
    parser.add_argument("--expected-fw", type=number, default=5279)
    parser.add_argument("--expected-hw", type=number, help="Set after qualification on known-good hardware")
    parser.add_argument("--expected-oem", type=int, choices=[0, 1])
    parser.add_argument("--reads", type=int, default=20)
    parser.add_argument("--log-dir", type=Path, default=Path(__file__).with_name("logs"))
    args = parser.parse_args()
    if not 0x08 <= args.address <= 0x77 or not 2 <= args.reads <= 1000:
        parser.error("Use an address from 0x08 to 0x77 and 2 to 1000 reads")
    if not 1 <= args.expected_fw <= 65535:
        parser.error("Expected firmware must be 1 to 65535; zero is never a production PASS")
    if args.expected_hw is not None and not 0 <= args.expected_hw <= 255:
        parser.error("Expected hardware must be 0 to 255")
    report = {"test": "PTX30W I2C communication", "script_version": "0.1-bench-validation",
              "utc": datetime.now(timezone.utc).isoformat(), "board_id": args.board_id,
              "address": args.address, "frequency_hz": 100000, "requested_reads": args.reads,
              "expected_fw": args.expected_fw, "expected_hw": args.expected_hw,
              "expected_oem": args.expected_oem, "initial_wake_retry": False, "responses": []}
    bus = None
    code = 1
    try:
        if not args.list:
            report["board_id"] = (args.board_id or input("Board serial/ID: ")).strip()
            if not report["board_id"]:
                raise TestFailure("Board ID must not be empty")
            args.log_dir.mkdir(parents=True, exist_ok=True)
        bus = FtdiI2c(args.dll)
        channels = bus.channels()
        if args.list:
            print(json.dumps(channels, indent=2))
            return 0
        candidates = [c for c in channels if c["serial"] == args.serial] if args.serial else channels
        if len(candidates) != 1:
            raise TestFailure(f"Select exactly one adapter with --serial; found: {channels}")
        adapter = candidates[0]
        if adapter["type"] != 8:  # FT_DEVICE_232H
            raise TestFailure("This fixture requires an FT232H cable")
        report["adapter"] = adapter
        bus.open(adapter["index"])
        result, message, code = run_reads(bus, args, report)
        report.update(result=result, message=message)
    except (Exception, KeyboardInterrupt) as exc:
        report.update(result="FAIL", message=f"{type(exc).__name__}: {exc}")
    finally:
        if bus:
            try:
                bus.close()
            except Exception as exc:
                report.update(result="FAIL", message=f"Adapter cleanup error: {exc}")
                code = 1
    if args.list:
        print(report.get("message", "Adapter enumeration failed"))
        return 1
    try:
        filename = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S_%fZ.json")
        log_path = args.log_dir / filename
        args.log_dir.mkdir(parents=True, exist_ok=True)
        log_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    except OSError as exc:
        print(f"FAIL: Unable to save test record: {exc}")
        return 1
    print(f"{report['result']}: {report['message']}")
    if "device" in report:
        print(json.dumps(report["device"], indent=2))
    print(f"Log: {log_path.resolve()}")
    return code


if __name__ == "__main__":
    sys.exit(main())
