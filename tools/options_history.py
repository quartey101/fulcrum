"""Convert one Cboe Option Trades contract to an event-order replay and evaluate it."""
import argparse
import collections
import csv
from datetime import datetime
from decimal import Decimal
import hashlib
import io
import json
from pathlib import Path
import zipfile

from walk_forward import evaluate, walk

POLICIES = ("10", "0", "30", "adaptive", "cost", "off")
TAPE_HEADER = ("time_ns", "seq", "event", "price_ticks", "ask_ticks", "qty", "ask_qty")


def rows(path):
    if path.suffix.lower() == ".csv":
        with path.open(encoding="utf-8-sig", newline="") as f:
            yield from csv.DictReader(f)
        return
    with zipfile.ZipFile(path) as outer:
        files = [n for n in outer.namelist() if Path(n).name.startswith("UnderlyingOptionsTrades_")
                 and n.endswith((".zip", ".csv"))]
        if len(files) != 1 or outer.getinfo(files[0]).file_size > 256 * 1024**2:
            raise ValueError("expected one Cboe trades file up to 256 MiB")
        data = outer.read(files[0])
        if files[0].endswith(".zip"):
            with zipfile.ZipFile(io.BytesIO(data)) as inner:
                if len(inner.infolist()) != 1 or inner.infolist()[0].file_size > 256 * 1024**2:
                    raise ValueError("expected a single trades CSV")
                data = inner.read(inner.infolist()[0])
        yield from csv.DictReader(io.StringIO(data.decode("utf-8-sig")))


def day(text):
    return datetime.strptime(text, "%m/%d/%Y" if "/" in text else "%Y-%m-%d").date()


def cents(text):
    value = Decimal(text) * 100
    if not value.is_finite() or value != int(value):
        raise ValueError("price off penny grid")
    return int(value) * 100


def convert(source, symbol, asof, expiry, strike, right):
    events = []
    counts = collections.Counter()
    seen = set()
    for row in source:
        if not any(row.values()):
            continue
        counts["rows"] += 1
        if (row["underlying_symbol"] != symbol or row["root"] != symbol
                or row["option_type"] != right or Decimal(row["strike"]) != strike
                or day(row["market_date"]) != asof or day(row["expiration"]) != expiry):
            continue
        counts["contract"] += 1
        if row["trade_condition_id"] != "18" or row["canceled_trade_condition_id"] != "0":
            counts["excluded_condition"] += 1
            continue
        try:
            bid, ask, price, stock_bid, stock_ask = (cents(row[k]) for k in
                ("best_bid", "best_ask", "trade_price", "underlying_bid", "underlying_ask"))
            qty, seq = int(row["trade_size"]), int(row["sequence_number"])
            if not (0 < bid < ask and 0 < stock_bid < stock_ask and 0 < qty < 2**32
                    and 0 <= seq < 2**63 and min(int(row["best_bid_size"]),
                                                int(row["best_ask_size"])) > 0):
                raise ValueError("unusable quote")
        except (ValueError, ArithmeticError):
            counts["invalid_market"] += 1
            continue
        if price not in (bid, ask):
            counts["ambiguous"] += 1
            continue
        if seq in seen:
            raise ValueError("duplicate trade sequence")
        seen.add(seq)
        side = "buy" if price == ask else "sell"
        counts[side] += 1
        events.append((seq, stock_bid, stock_ask, side, price, qty))
    if not events:
        raise ValueError("no qualifying prints for this contract")
    return sorted(events), dict(counts)


def write_tape(path, events, depth):
    with path.open("w", newline="") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(TAPE_HEADER)
        for seq, bid, ask, side, price, qty in events:
            # The source sample omits the hour. Freeze model time, order by sequence.
            writer.writerow((0, 2*seq, "top", bid, ask, depth, depth))
            writer.writerow((0, 2*seq+1, side, price, 0, qty, 0))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--symbol", default="AAPL")
    parser.add_argument("--date", type=day, default="2026-01-07")
    parser.add_argument("--expiry", type=day, default="2026-01-09")
    parser.add_argument("--strike", type=Decimal, default="262.50")
    parser.add_argument("--right", choices=["C", "P"], default="C")
    parser.add_argument("--block-size", type=int, default=300)
    parser.add_argument("--depth", type=int, default=100)
    parser.add_argument("--out", type=Path, default=Path("out/options"))
    parser.add_argument("--exe", type=Path, default=Path("build/release/fulcrum"))
    args = parser.parse_args()
    days = (args.expiry-args.date).days
    if days <= 0 or not 0 < args.depth < 2**32 or args.strike <= 0:
        parser.error("positive maturity, strike and depth required")
    events, counts = convert(rows(args.source), args.symbol, args.date, args.expiry,
                             args.strike, args.right)
    width = args.block_size
    if width < 1 or len(events) < 6 * width:
        parser.error("need at least six complete blocks and a positive block size")
    blocks = len(events)//(2*width)*2
    args.out.mkdir(parents=True, exist_ok=True)
    write_tape(args.out/"session.csv", events, args.depth)
    contract = ("call" if args.right == "C" else "put", str(args.strike), str(days),
                "0.04", "0", "0.20")
    # Fixed windows avoid using future volume to choose earlier boundaries.
    paths = []
    for i in range(blocks):
        path = args.out/f"block-{i+1}.csv"
        write_tape(path, events[i*width:(i+1)*width], args.depth)
        paths.append(path)
    report = walk(list(range(1, blocks+1)), lambda i, p: evaluate(args.exe, paths[i], p, 2, 0, contract),
                  4, 2, 0.5, POLICIES)
    with (args.out/"options-heldout.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(report[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(report)
    summary = dict(symbol=args.symbol, trade_date=args.date.isoformat(),
                   expiry=args.expiry.isoformat(), model=contract, counts=counts,
                   source_sha256=hashlib.sha256(args.source.read_bytes()).hexdigest(),
                   replay_sha256=hashlib.sha256((args.out/"session.csv").read_bytes()).hexdigest(),
                   depth_assumption=args.depth, fee_ticks=2, clock="sequence only",
                   block_width=width, trailing_prints=len(events)-blocks*width, held_out=len(report), policies=POLICIES,
                   selected_pnl=round(sum(r["pnl"] for r in report), 6),
                   fixed_pnl=round(sum(r["fixed_pnl"] for r in report), 6),
                   worst_drawdown=max(r["drawdown"] for r in report),
                   fixed_worst_drawdown=max(r["fixed_drawdown"] for r in report))
    text = json.dumps(summary, indent=2, allow_nan=False)
    (args.out/"options.json").write_text(text+"\n")
    print(text)


if __name__ == "__main__":
    main()
