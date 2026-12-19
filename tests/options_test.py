import csv
from datetime import date
from decimal import Decimal
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/"tools"))
from options_history import convert

EXE = sys.argv.pop(1)
ROW = dict(underlying_symbol="XYZ", root="XYZ", option_type="P", strike="100",
           expiration="2025-01-03", market_date="2025-01-01", trade_condition_id="18",
           canceled_trade_condition_id="0", trade_size="2", best_bid="1.00", best_ask="1.02",
           best_bid_size="7", best_ask_size="2", underlying_bid="99.99", underlying_ask="100.01",
           sequence_number="1", trade_price="1.02")


class History(unittest.TestCase):
    def test_classification(self):
        args = ("XYZ", date(2025, 1, 1), date(2025, 1, 3), Decimal(100), "P")
        prints = [dict(ROW, sequence_number="2", trade_price="1"), ROW,
                  dict(ROW, trade_price="1.01"), dict(ROW, underlying_bid="100.02"),
                  dict(ROW, canceled_trade_condition_id="1"), dict(ROW, root="OTHER")]
        events, counts = convert(prints, *args)
        self.assertEqual([e[3] for e in events], ["buy", "sell"])
        self.assertEqual(counts["invalid_market"], 1)
        self.assertEqual(counts["ambiguous"], 1)
        self.assertEqual(counts["excluded_condition"], 1)
        with self.assertRaises(ValueError):
            convert([ROW, ROW], *args)

    def test_contract_replay(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder)/"example.csv"
            with source.open("w", newline="") as f:
                writer = csv.DictWriter(f, fieldnames=list(ROW))
                writer.writeheader()
                for i in range(13):
                    writer.writerow(dict(ROW, sequence_number=str(i)))
            subprocess.check_output([sys.executable, "-B", ROOT/"tools/options_history.py",
                                     source, "--exe", EXE, "--out", folder, "--symbol", "XYZ",
                                     "--date", "2025-01-01", "--expiry", "2025-01-03",
                                     "--strike", "100", "--right", "P", "--block-size", "2"])
            summary = json.loads((Path(folder)/"options.json").read_text())
            self.assertEqual(summary["held_out"], 2)
            self.assertEqual(summary["trailing_prints"], 1)
            self.assertEqual(summary["model"][:3], ["put", "100", "2"])


if __name__ == "__main__":
    unittest.main()
