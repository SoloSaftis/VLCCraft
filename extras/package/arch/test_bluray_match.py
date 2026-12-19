# SPDX-License-Identifier: GPL-2.0-or-later
import importlib.util
import io
import tempfile
import unittest
from pathlib import Path

spec = importlib.util.spec_from_file_location("matcher", Path(__file__).with_name("bluray-match.py"))
matcher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(matcher)


class EditionTests(unittest.TestCase):
    def setUp(self):
        self.disc = b"a" * 40
        self.row = b"0x" + b"b" * 40 + b" = DEMO_DISC (Test title) | U | simulated\n"

    def lookup(self, rows, label="DEMO_DISC"):
        return matcher.records(io.BytesIO(rows), self.disc, label)

    def test_exact_takes_priority(self):
        exact = b"0x" + self.disc + b" = Other | U | simulated\n"
        self.assertFalse(self.lookup(self.row + exact))
        self.assertFalse(self.lookup(exact + self.row))

    def test_whole_label(self):
        self.assertEqual(len(self.lookup(self.row, "demo_disc")), 1)
        for label in ("", "DEMO", "DEMO_DISC_2", "DEMO_DISC\n", "DEMO|DISC"):
            self.assertFalse(self.lookup(self.row, label))

    def test_limits(self):
        self.assertFalse(self.lookup(self.row * 33))
        self.assertFalse(self.lookup(self.row + b"x" * (matcher.MAX_LINE + 1)))
        self.assertFalse(self.lookup(self.row.replace(b"| U |", b"| D |")))

    def test_packets(self):
        packet = bytes(4) + bytes([71, 0, 0, 16]) + bytes(184)
        self.assertTrue(matcher.transport(packet * 32))
        self.assertFalse(matcher.transport(packet * 31))
        self.assertFalse(matcher.transport(packet * 31 + bytes(192)))

    def test_reject_duplicate_sample_and_links(self):
        with tempfile.TemporaryDirectory() as folder:
            base = Path(folder)
            stream = base / "BDMV/STREAM"
            stream.mkdir(parents=True)
            outside = base / "outside"
            outside.write_bytes(bytes(matcher.UNIT) + b"X" * matcher.UNIT)
            (stream / "00000.m2ts").symlink_to(outside)
            (stream / "00001.m2ts").write_bytes(bytes(matcher.UNIT * 4))
            self.assertFalse(matcher.samples(base))
            (stream / "00002.m2ts").write_bytes(outside.read_bytes() * 3)
            self.assertEqual(len(matcher.samples(base)), 2)


if __name__ == "__main__":
    unittest.main()
