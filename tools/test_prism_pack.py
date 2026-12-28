import struct
import unittest
from pathlib import Path

from prism_pack import pack, verify

ROOT = Path(__file__).resolve().parents[1]
IMPORT = ROOT / "data/prism/import"


class PackageTests(unittest.TestCase):
    def test_native_package(self):
        sample = ROOT / "tools/prism_samples/Pulse.prism"
        packed = (IMPORT / "Pulse.prism").read_bytes()
        self.assertEqual(verify(packed).keys(), {"manifest.json"})
        # A checkout may convert the source JSON to CRLF.
        self.assertEqual(verify(packed)["manifest.json"].decode().splitlines(),
                         (sample / "manifest.json").read_text().splitlines())

    def test_folder_round_trip(self):
        for name in ("Probe.prism", "Budget.prism", "SystemMonitor.prism", "Counter.prism",
                     "SensorDashboard.prism", "HTTPServer.prism"):
            src = IMPORT / name
            self.assertEqual(verify(pack(src)), {f.name: f.read_bytes() for f in src.iterdir()})

    def test_bad_packages(self):
        good = pack(IMPORT / "Probe.prism")
        bad = [good[:-1], good + b"x", b"FAIL" + good[4:],
               good.replace(b"main.lua", b"../x.lua", 1),
               good[:-1] + bytes([good[-1] ^ 1]),
               good[:5] + b"\x04" + good[6:] * 2]
        for blob in bad:
            with self.subTest(length=len(blob)):
                with self.assertRaises((ValueError, struct.error)):
                    verify(blob)


if __name__ == "__main__":
    unittest.main()
