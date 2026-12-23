#!/usr/bin/env python3
"""Reproduce the hedge comparison and offline HTML report with Python's standard library."""
import argparse
import base64
import csv
import io
import json
import math
from pathlib import Path
import random
import subprocess
import statistics
import tempfile

from vantage_report import workspace


def run(*args):
    result = subprocess.run(args, text=True, capture_output=True)
    if result.returncode:
        raise SystemExit(f"{args[0]} failed: {result.stderr or result.stdout}")
    return result.stdout


def synthetic(exe, folder, seed=165):
    """Produce a two-sided ITCH stream, then interleave synthetic customer orders."""
    rng = random.Random(seed)
    feed = folder / "sample.bin"
    minute = 60_000_000_000
    refs = {}
    orders = []
    mid = 10000  # cents
    with feed.open("wb") as binary:
        for i in range(180):
            move = 0 if not i else round(rng.gauss(0, 9))
            mid += move
            # Move the far side first so intermediate quotes never cross.
            for side in ("SB" if move > 0 else "BS"):
                def be(value, size):
                    return value.to_bytes(size, "big")
                seq = i * 2 + (1 if side == "B" else 2)
                header = be(1, 2) + be(0, 2) + be(i * minute, 6)
                price = be((mid + (1 if side == "S" else -1)) * 100, 4)
                size = be(rng.randint(50, 250), 4)
                if side not in refs:
                    msg = b"A" + header + be(seq, 8) + side.encode() + size + b"DEMO    " + price
                else:
                    msg = b"U" + header + be(refs[side], 8) + be(seq, 8) + size + price
                binary.write(be(len(msg), 2) + msg)
                refs[side] = seq
            if i % 3 == 1:
                direction = rng.choice(["buy", "sell"])
                orders.append([i * minute + minute // 2, 1000 + i, direction, 0, 0, 1, 0])
    snapshots = run(exe, "itch", feed, "DEMO")
    (folder / "stock.csv").write_text(snapshots)
    rows = list(csv.reader(io.StringIO(snapshots)))
    tape = folder / "session.csv"
    with tape.open("w", newline="") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(rows[0])
        writer.writerows(sorted(rows[1:] + orders, key=lambda r: (int(r[0]), int(r[1]))))
    return tape


def compare(exe, tape, folder):
    experiments = []
    for band in ["0", "10", "30", "off"]:
        raw = run(exe, "study", tape, band)
        (folder / f"band-{band}.csv").write_text(raw)
        rows = list(csv.DictReader(io.StringIO(raw)))
        for row in rows:
            for key in row.keys() - {"event", "rejections", "time_ns", "seq"}:
                row[key] = float(row[key]) if "." in row[key] else int(row[key])
        # Independent inventory and cash reconciliation on every fill.
        cash = shares = contracts = 0
        for row in rows:
            contracts += row["option_qty"]
            shares += row["hedge_qty"]
            cash -= row["option_ticks"] * row["option_qty"] * 100
            cash -= row["hedge_ticks"] * row["hedge_qty"]
            if (cash, shares, contracts) != (row["cash_ticks"], row["shares"], row["contracts"]):
                raise ValueError("ledger failed to reconcile")
        summary = dict(band=band, pnl=rows[-1]["pnl"],
                       drawdown=max(r["drawdown"] for r in rows),
                       turnover=sum(abs(r["hedge_qty"]) for r in rows),
                       hedge_fills=sum(bool(r["hedge_qty"]) for r in rows),
                       option_fills=sum(bool(r["option_qty"]) for r in rows),
                       rms_delta=math.sqrt(sum(r["delta"] ** 2 for r in rows) / len(rows)),
                       stress=max(r["stress"] for r in rows))
        for key in ("hedge_fill_rate", "option_fill_rate", "hedge_full_rate", "option_full_rate",
                    "hedge_slippage", "slippage_per_share", "slippage_bps", "option_slippage"):
            summary[key] = rows[-1][key]
        experiments.append(dict(summary=summary, rows=rows))
    with (folder / "comparison.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=experiments[0]["summary"].keys())
        writer.writeheader()
        writer.writerows(case["summary"] for case in experiments)
    return experiments


def replicate(exe, folder, n):
    """Paired experiments. Change only the underlying random seed across tapes."""
    summaries = []
    with tempfile.TemporaryDirectory() as dest:
        for seed in range(166, 166 + n):
            tape = synthetic(exe, Path(dest), seed)
            for case in compare(exe, tape, Path(dest)):
                summaries.append(dict(seed=seed, **case["summary"]))
    with (folder / "replications.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=summaries[0].keys())
        writer.writeheader()
        writer.writerows(summaries)
    aggregate = []
    for i in range(4):
        group = summaries[i::4]
        pnl = [x["pnl"] for x in group]
        aggregate.append(dict(band=group[0]["band"], n=n, mean=statistics.mean(pnl),
                              sd=statistics.stdev(pnl),
                              fills=statistics.mean(x["hedge_fills"] for x in group),
                              delta=statistics.mean(x["rms_delta"] for x in group),
                              dd=statistics.mean(x["drawdown"] for x in group)))
    return aggregate


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=Path("build/release"))
    parser.add_argument("--out", type=Path, default=Path("out/research"))
    parser.add_argument("--tape", type=Path, help="Use an existing stock and option flow CSV")
    parser.add_argument("--replications", type=int, default=24,
                        help="Extra synthetic paths for the demo, 0 to skip")
    parser.add_argument("--evidence", type=Path, help="Embed results generated by experiments/")
    args = parser.parse_args()
    if args.replications < 0 or args.replications == 1:
        parser.error("replications must be zero or at least two")
    args.out.mkdir(parents=True, exist_ok=True)
    exe = args.build.resolve() / "fulcrum"
    tape = args.tape or synthetic(exe, args.out)
    experiments = compare(exe, tape, args.out)
    aggregate = []
    if not args.tape and args.replications:
        aggregate = replicate(exe, args.out, args.replications)
    metrics = run(args.build.resolve() / "fulcrum_validate")
    (args.out / "validation.csv").write_text(metrics)
    validation = next(csv.DictReader(io.StringIO(metrics)))
    here = Path(__file__).parent
    font = base64.b64encode((here / "assets/dm-sans.woff2").read_bytes()).decode()
    styles = (here / "dashboard.css").read_text().replace("__FONT__", font)
    market = base64.b64encode((here / "assets/market.png").read_bytes()).decode()
    license_text = (here / "assets/OFL.txt").read_text()
    viewer = workspace(font)
    (args.out / "Vantage.html").write_text(viewer)
    template = ((here / "report.html").read_text()
                .replace("__STYLES__", styles)
                .replace("__VANTAGE__", base64.b64encode(viewer.encode()).decode())
                .replace("__MARKET__", market)
                .replace("__CONTROLS__", (here / "controls.js").read_text())
                .replace("__PAGES__", (here / "pages.js").read_text())
                .replace("__CHARTS__", (here / "charts.js").read_text())
                .replace("</head>", f"<!-- DM Sans\n{license_text} -->\n</head>"))
    evidence = None
    if args.evidence:
        evidence = {}
        for key in ["risk", "asian"]:
            evidence[key] = json.loads((args.evidence / (key + ".json")).read_text())
        for key in ["portfolio","positions","hedge-summary","convergence","surface","quantlib"]:
            with (args.evidence / (key + ".csv")).open() as f:
                evidence[key] = list(csv.DictReader(f))
    data = json.dumps(dict(cases=experiments, model=validation, demo=not args.tape,
                           aggregate=aggregate, evidence=evidence),
                      separators=(",", ":"), allow_nan=False).replace("<", r"\u003c")
    report = args.out / "Fulcrum.html"
    report.write_text(template.replace("__RESEARCH_DATA__", data))
    print(report)


if __name__ == "__main__":
    main()
