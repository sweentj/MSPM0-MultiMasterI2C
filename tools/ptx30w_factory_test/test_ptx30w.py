"""Protocol/acceptance checks only; these do not simulate electrical hardware."""
import argparse
import unittest

from ptx30w_test import decode_rss, run_reads, TestFailure, TransferFailure


def frame(fw=5279, hw=1, oem=0):
    return bytes.fromhex("00 16 20 00") + bytes([hw]) + fw.to_bytes(2, "big") + bytes(range(16)) + bytes([oem])


class Bus:
    def __init__(self, responses):
        self.responses = iter(responses)

    def exchange(self, address, command, size):
        assert address == 0x4B
        assert command == bytes.fromhex("00 02 20 15")
        assert size == 24
        result = next(self.responses)
        if isinstance(result, Exception):
            raise result
        return result


class ProtocolTests(unittest.TestCase):
    def run_samples(self, *responses):
        args = argparse.Namespace(reads=2, address=0x4B, expected_hw=None,
                                  expected_oem=None, expected_fw=5279)
        return run_reads(Bus(responses), args, {"responses": []})

    def test_decode_and_pass(self):
        self.assertEqual(decode_rss(frame())["firmware"], 5279)
        self.assertEqual(self.run_samples(frame(), frame())[0], "PASS")

    def test_bad_frames_fail(self):
        good = frame()
        for bad in (good[:-1], bytes.fromhex("00 15") + good[2:],
                    good[:3] + b"\x04" + good[4:], good[:-1] + b"\xFF",
                    good[:2] + b"\x22" + good[3:]):
            with self.subTest(raw=bad.hex()), self.assertRaises(TestFailure):
                decode_rss(bad)

    def test_identity_drift_fails(self):
        with self.assertRaises(TestFailure):
            self.run_samples(frame(), frame(hw=2))

    def test_wrong_firmware_fails(self):
        with self.assertRaises(TestFailure):
            self.run_samples(frame(fw=5123), frame(fw=5123))

    def test_unconfigured_requires_review(self):
        self.assertEqual(self.run_samples(frame(fw=0), frame(fw=0))[2], 2)

    def test_first_wake_nack_only(self):
        nack = TransferFailure("I2C write", 2, 0, 4)
        self.assertEqual(self.run_samples(nack, frame(), frame())[0], "PASS")
        with self.assertRaises(TransferFailure):
            self.run_samples(frame(), nack)


if __name__ == "__main__":
    unittest.main()
