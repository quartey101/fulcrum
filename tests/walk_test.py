import sys
from pathlib import Path
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from walk_forward import walk, manifest


class Walk(unittest.TestCase):
    def test_no_lookahead(self):
        calls = []
        def measure(i, policy):
            calls.append((i, policy))
            return (100 if policy == ("30" if i < 2 else "0") else 0, 0, 1)
        rows = walk(list(range(6)), measure, 2, 2, 0.5)
        self.assertEqual([x["policy"] for x in rows], ["30", "30", "0", "0"])
        self.assertEqual([x["session"] for x in rows], [2, 3, 4, 5])
        self.assertEqual(len(calls), len(set(calls)))
        self.assertTrue(all(r["train_end"] < r["session"] for r in rows))
        self.assertEqual(next(p for i, p in calls if i == 2), "30")

    def test_validation(self):
        with self.assertRaises(ValueError):
            walk([1, 2, 3], None, 2, 2, 0)
        with tempfile.TemporaryDirectory() as tmp:
            f = Path(tmp) / "manifest.csv"
            f.write_text("date,tape\n2020-01-02,manifest.csv\n2020-01-01,manifest.csv\n")
            with self.assertRaises(ValueError):
                manifest(f)

if __name__ == "__main__":
    unittest.main()
