import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "bench"))
from bare_metal import cpus, parse_perf, EVENTS


class Counters(unittest.TestCase):
    def test_cpu_list(self):
        self.assertEqual(cpus("0,3-5,7\n"), {0, 3, 4, 5, 7})
        self.assertFalse(cpus(""))

    def test_must_be_measured(self):
        complete = "\n".join(f"200,,{event}:u,5000,100.00,," for event in EVENTS)
        self.assertEqual(parse_perf(complete)["cycles"], 200)
        for bad in ("", complete.replace("200,", "<not counted>,"),
                    complete.replace("100.00", "60.25"), complete.replace("branches", "other")):
            with self.assertRaises(ValueError):
                parse_perf(bad)


if __name__ == "__main__":
    unittest.main()
