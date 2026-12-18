"""Use only the tape and policy parameters to predict the complete replay ledger."""
import csv
import hashlib
import io
from itertools import zip_longest
import math
from pathlib import Path
import random
import subprocess
import sys
import tempfile

from reference_backtest import Config, backtest

POLICIES = [
    ("study off", Config(enabled=False)),
    ("study 0", Config()),
    ("study 10", Config(band=10)),
    ("study 30", Config(band=30)),
    ("study 0 0 1500", Config(latency=1_500_000_000)),
    ("study 10 50 1500", Config(band=10, share_fee=50, latency=1_500_000_000)),
    ("study adaptive 50 0", Config(adaptive=True, share_fee=50)),
    ("study cost 50 0", Config(cost_aware=True, share_fee=50)),
    ("study interval", Config(interval=300_000_000_000)),
    ("replay put 102 45 0.03 0.01 0.25", Config(right="put", strike=102, days=45,
                                                rate=.03, dividend=.01, volatility=.25)),
]


def generate(path, seed):
    rng = random.Random(seed)
    mid = 10000
    rows = []
    for i in range(60):
        now = i*30_000_000_000
        mid += rng.randint(-60, 60)
        if i == 44 and seed % 3 == 0:
            mid += 1800
        if i == 25:
            update = ["unavailable", 0, 0, 0, 0]
        elif i % 5:
            update = ["top", 100*(mid-1), 100*(mid+1), rng.randint(1, 120), rng.randint(1, 120)]
        else:
            update = ["stock", 100*(mid-2), 100*(mid+2), rng.randint(1, 100)]
        rows.append([now, 1, *update])
        for seq in (2, 3):
            side = rng.choice(("buy", "sell"))
            rows.append([now+(seq-2)*2_000_000_000, seq, side, rng.choice((0, 0, 0, 25000)),
                         0, rng.choice((1, 1, 2)), 0])
    rng.shuffle(rows)
    with path.open("w", newline="") as f:
        csv.writer(f).writerows(rows)


def check(exe):
    count = 0
    worst = 0.
    digest = hashlib.sha256()
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)/"tape.csv"
        for seed in range(166, 190):
            generate(path, seed)
            for args, config in POLICIES:
                cmd, *params = args.split()
                raw = subprocess.check_output([exe, cmd, path, *params], stderr=subprocess.PIPE)
                digest.update(raw)
                observed = csv.DictReader(io.StringIO(raw.decode()))
                for i, (a, b) in enumerate(zip_longest(backtest(path, config), observed), 1):
                    where = f"seed {seed} {args} row {i}"
                    if not a or not b or list(a) != list(b):
                        raise SystemExit(f"{where}: schema or row count mismatch {a} {b}")
                    for key, expected in a.items():
                        if isinstance(expected, float):
                            error = abs(float(b[key])-expected)
                            ok = math.isfinite(error) and error <= 5.01e-7
                            worst = max(worst, error)
                        else:
                            ok = str(expected) == b[key]
                        if not ok:
                            raise SystemExit(f"{where} column {key}: Python {expected!r}, C++ {b[key]!r}")
                    count += 1
    print(f"24 sessions, {len(POLICIES)} configurations, {count} rows, max abs error {worst:.15g}")
    print("Concatenated C++ ledger SHA-256", digest.hexdigest())


if __name__ == "__main__":
    check(sys.argv[1] if len(sys.argv) > 1 else "build/release/fulcrum")
