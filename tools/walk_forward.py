"""Select hedge policies on past sessions and score held-out sessions once."""
import argparse
import csv
from datetime import date
import io
import json
import math
from pathlib import Path
import statistics
import tempfile

from research import run, synthetic

POLICIES = ("10", "0", "30", "adaptive", "cost", "interval", "off")
BASELINE = "10"


def manifest(path):
    with path.open(newline="") as f:
        rows = list(csv.DictReader(f))
    sessions = []
    seen = set()
    for row in rows:
        day = date.fromisoformat(row["date"]).isoformat()
        tape = (path.parent / row["tape"]).resolve(strict=True)
        if (sessions and day <= sessions[-1][0]) or tape in seen:
            raise ValueError("expected distinct tapes in strictly increasing date order")
        seen.add(tape)
        sessions.append((day, tape))
    return sessions


def evaluate(exe, tape, policy, fee, delay, contract=()):
    reader = csv.DictReader(io.StringIO(run(exe, "study", tape, policy, str(fee), str(delay), *contract)))
    drawdown = turnover = 0
    flow = False
    last = None
    for row in reader:
        flow |= row["event"] in ("buy", "sell")
        turnover += abs(int(row["hedge_qty"]))
        drawdown = max(drawdown, float(row["drawdown"]))
        last = row
    if not flow:
        raise ValueError(f"{tape} needs option customer flow as well as stock quotes")
    pnl = float(last["pnl"])
    if not all(map(math.isfinite, (pnl, drawdown))):
        raise ValueError("non-finite result")
    return pnl, drawdown, turnover


def walk(days, measure, train, test, penalty, policies=POLICIES):
    if min(train, test) <= 0 or len(days) < train + test or (len(days)-train) % test:
        raise ValueError("provide a training window and an integral number of test windows")
    if not math.isfinite(penalty) or penalty < 0:
        raise ValueError("invalid drawdown penalty")
    results = []
    cache = {}

    def stats(i, policy):
        if (i, policy) not in cache:
            cache[i, policy] = measure(i, policy)
        return cache[i, policy]

    for start in range(train, len(days), test):
        def score(policy):
            values = [stats(i, policy) for i in range(start-train, start)]
            return statistics.mean(pnl - penalty*dd for pnl, dd, _ in values)
        scores = {p: score(p) for p in policies}
        winner = max(scores, key=scores.get)
        # Freeze one policy before reading any result in this block.
        for i in range(start, start+test):
            pnl, dd, volume = stats(i, winner)
            fixed, fixed_dd, fixed_volume = stats(i, BASELINE)
            results.append(dict(fold=1+(start-train)//test, train_start=days[start-train],
                                train_end=days[start-1], session=days[i], policy=winner,
                                training_score=scores[winner], pnl=pnl, drawdown=dd,
                                shares=volume, fixed_pnl=fixed, fixed_drawdown=fixed_dd,
                                fixed_shares=fixed_volume, difference=pnl-fixed))
        cache = {k: v for k, v in cache.items() if k[0] >= start+test-train}
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--manifest", type=Path, help="ordered date,tape CSV")
    source.add_argument("--synthetic", type=int, help="number of generated sessions")
    parser.add_argument("--exe", type=Path, default=Path("build/release/fulcrum"))
    parser.add_argument("--out", type=Path, default=Path("out/walk"))
    parser.add_argument("--train", type=int, default=12)
    parser.add_argument("--test", type=int, default=3)
    parser.add_argument("--fee", type=int, default=2, help="ticks per hedge share")
    parser.add_argument("--delay", type=int, default=1, help="milliseconds")
    parser.add_argument("--penalty", type=float, default=0.5)
    args = parser.parse_args()
    if min(args.fee, args.delay) < 0:
        parser.error("negative fee or delay")
    with tempfile.TemporaryDirectory() as tmp:
        if args.manifest:
            sessions = manifest(args.manifest)
        else:
            sessions = []
            for i in range(args.synthetic):
                folder = Path(tmp) / str(i)
                folder.mkdir()
                sessions.append((f"seed-{166+i}", synthetic(args.exe, folder, 166+i)))
        rows = walk([day for day, _ in sessions],
                    lambda i, p: evaluate(args.exe, sessions[i][1], p, args.fee, args.delay),
                    args.train, args.test, args.penalty)
    summary = dict(source="manifest" if args.manifest else "synthetic", policies=POLICIES,
                   baseline=BASELINE, train=args.train, test=args.test, penalty=args.penalty,
                   fee_ticks=args.fee, delay_ms=args.delay, folds=rows[-1]["fold"],
                   held_out=len(rows), wins=sum(r["difference"] > 0 for r in rows),
                   mean_difference=statistics.mean(r["difference"] for r in rows))
    for prefix in ("", "fixed_"):
        summary[prefix+"total_pnl"] = math.fsum(r[prefix+"pnl"] for r in rows)
        summary[prefix+"worst_session_drawdown"] = max(r[prefix+"drawdown"] for r in rows)
    args.out.mkdir(exist_ok=True, parents=True)
    with (args.out / "heldout.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    report = json.dumps(summary, indent=2, allow_nan=False)
    (args.out / "walk.json").write_text(report+"\n")
    print(report)


if __name__ == "__main__":
    main()
