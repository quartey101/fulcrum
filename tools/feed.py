"""Convert a LOBSTER message/book pair to a validated top-of-book replay stream."""
import argparse
import csv
from decimal import Decimal
import hashlib
import io
from itertools import zip_longest
import json
from pathlib import Path
import sys
import time
import zipfile


class Sequence:
    """Use only with a contiguous source before filtering, never with symbol subsets."""
    def __init__(self):
        self.last = None
        self.synced = False

    def accept(self, seq, snapshot=False):
        if self.last is not None and seq <= self.last:
            raise ValueError("duplicate" if seq == self.last else "out of order")
        if not snapshot and (not self.synced or seq != self.last + 1):
            self.synced = False
            raise ValueError("sequence gap, require new snapshot")
        self.last, self.synced = seq, True


def convert(messages, levels, stream, speed=0, limit=None):
    if speed < 0:
        raise ValueError("negative replay speed")
    writer = csv.writer(stream, lineterminator="\n")
    writer.writerow("time_ns,seq,event,price_ticks,ask_ticks,qty,ask_qty".split(","))
    start, clock, valid, sent = None, time.monotonic(), False, 0
    previous = -1
    for seq, (message, level) in enumerate(zip_longest(messages, levels), 1):
        if limit and seq > limit:
            break
        if message is None or level is None or len(level) < 4 or len(message) < 6:
            raise ValueError(f"unpaired or malformed event {seq}")
        timestamp = int(Decimal(message[0]) * 10**9)
        if timestamp < previous:
            raise ValueError("source time reversal")
        previous = timestamp
        if start is None:
            start = timestamp
        t = timestamp - start
        ask, aq, bid, bq = map(int, level[:4])
        if speed:
            time.sleep(max(0, clock + t / 1e9 / speed - time.monotonic()))
        if 0 < bid < ask < 9999999999 and bq > 0 and aq > 0 and message[1] != "7":
            writer.writerow((t, seq, "top", bid, ask, bq, aq))
            valid = True
        elif valid:
            writer.writerow((t, seq, "unavailable", 0, 0, 0, 0))
            valid = False
        else:
            continue
        sent += 1
        if speed:
            stream.flush()
    if not sent:
        raise ValueError("no usable observations")
    return sent


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    p.add_argument("--speed", type=float, default=0, help="virtual seconds per real second, 0 for maximum speed")
    p.add_argument("--limit", type=int)
    args = p.parse_args()
    with zipfile.ZipFile(args.archive) as z:
        def records(kind):
            name, = [n for n in z.namelist() if f"_{kind}_" in n and n.endswith(".csv")]
            return csv.reader(io.TextIOWrapper(z.open(name), encoding="ascii"))
        count = convert(records("message"), records("orderbook"), sys.stdout, args.speed, args.limit)
        print(json.dumps(dict(rows=count, sha256=hashlib.sha256(args.archive.read_bytes()).hexdigest())),
              file=sys.stderr)
