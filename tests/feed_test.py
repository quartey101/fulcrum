from pathlib import Path
import io
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from feed import convert, Sequence


class FeedTest(unittest.TestCase):
    def test_continuity(self):
        guard = Sequence()
        guard.accept(100, snapshot=True)
        guard.accept(101)
        for i in [101, 90, 103, 102]:
            with self.assertRaises(ValueError):
                guard.accept(i)
        guard.accept(120, snapshot=True)
        guard.accept(121)

    def test_pair(self):
        out = io.StringIO()
        msgs = [['0.001', '1', '', '', '', ''], ['0.002', '7', '', '', '', '']]
        book = [[101, 10, 99, 20]]*2
        self.assertEqual(convert(msgs, book, out), 2)
        self.assertIn('0,1,top,99,101,20,10', out.getvalue())
        self.assertIn('1000000,2,unavailable', out.getvalue())
        with self.assertRaises(ValueError):
            convert(msgs, book[:1], out)


if __name__ == "__main__":
    unittest.main()
