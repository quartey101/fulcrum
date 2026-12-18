"""Exercise the gzip pipe, digest check and atomic output behavior."""
import gzip
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

EXE = sys.argv.pop(1)
ROOT = Path(__file__).resolve().parents[1]


def marker(code):
    return struct.pack("!Hc10xc", 12, b"S", code)


class DailyFeed(unittest.TestCase):
    def test_publish_only_complete_days(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "input.gz"
            output = Path(tmp) / "quotes.csv"
            data = ((marker(b"O") + marker(b"S") + marker(b"Q"))
                    + (ROOT / "tests/golden/top.bin").read_bytes()
                    + marker(b"M") + marker(b"E") + marker(b"C"))
            valid = gzip.compress(data)
            source.write_bytes(valid)
            command = [sys.executable, ROOT / "tools/itch_day.py", source, "XYZ", output,
                       "--exe", EXE]
            stats = json.loads(subprocess.check_output(
                command + ["--sha256", hashlib.sha256(valid).hexdigest()]))
            # Three system messages precede the original fixture.
            rows = (ROOT / "tests/golden/top.csv").read_text().splitlines()
            for i in range(1, len(rows)):
                timestamp, seq, rest = rows[i].split(",", 2)
                rows[i] = f"{timestamp},{int(seq)+3},{rest}"
            expected = ("\n".join(rows)+"\n").encode()
            self.assertEqual(output.read_bytes(), expected)
            self.assertEqual(stats["bytes"], len(data))
            self.assertEqual(stats["output_sha256"], hashlib.sha256(expected).hexdigest())
            output.write_bytes(b"previous")
            for payload, args in [(valid, ["--sha256", "wrong"]), (valid[:-5], []),
                                  (gzip.compress(data[:-14]), [])]:
                source.write_bytes(payload)
                proc = subprocess.run(command + args, capture_output=True)
                self.assertNotEqual(proc.returncode, 0)
                self.assertEqual(output.read_bytes(), b"previous")


if __name__ == "__main__":
    unittest.main()
