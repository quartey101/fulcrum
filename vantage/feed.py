"""Generate deterministic order flow through Fulcrum's real loopback exchange."""

import argparse
import json
import math
import os
import random
import socket
import struct
import subprocess
import tempfile
import time
from pathlib import Path

REQUEST = struct.Struct("!BBHIQqI")
REPLY = struct.Struct("!BBHIQIIqqq")
MARKET = -(1 << 63)
BASE = [22840, 41520, 13860]


def receive(sock, size):
    buf = bytearray()
    while len(buf) < size:
        data = sock.recv(size - len(buf))
        if not data:
            raise EOFError("Missing exchange reply")
        buf.extend(data)
    return buf


def orders(s):
    """Maintain one quote per side/price and move the target band over time."""
    rng = random.Random(730 + s)
    quotes = {}
    uid = 0
    i = 0
    while True:
        i += 1
        uid += 1
        center = BASE[s] + round(2.5 * math.sin(i / 21 + s) + 1.8 * math.sin(i / 45))
        desired = {
            (a, center + (1 if a == 2 else -1) * k)
            for a in (1, 2)
            for k in range(1, 13)
        }
        stale = sorted(quotes.keys() - desired, key=lambda k: (abs(k[1] - center), k))
        missing = sorted(desired - quotes.keys(), key=lambda k: (abs(k[1] - center), k))
        a = 1 if rng.random() < 0.53 else 2
        key = None
        if stale:
            key = stale[0]
            action, oid, price, q = 3, quotes[key][0], 0, 0
        elif missing or i % 4:
            key = missing[0] if missing else rng.choice(sorted(desired))
            a, cents = key
            shape = 1 + 0.68 * math.cos(abs(cents - center) * 1.27 + i / 14 + a)
            q = 20 * rng.randint(2, 7) + round(220 * shape * rng.uniform(0.4, 2))
            action, oid, price = (
                (4, quotes[key][0], cents * 100)
                if key in quotes
                else (a, uid, cents * 100)
            )
        else:
            action, oid, price = a, uid, MARKET
            q = rng.randint(15, 320) if i % 20 else rng.randint(480, 1100)
        status, traded, left = yield REQUEST.pack(
            1, action, s, i & 0xFFFFFFFF, oid, price, q
        )
        if status:
            raise ValueError((i, action, status))
        if key:
            if left:
                quotes[key] = (oid, left)
            else:
                del quotes[key]
        for k in sorted(quotes, reverse=a == 2):
            if not traded:
                break
            if k[0] == a:
                continue
            maker, size = quotes[k]
            if size > traded:
                quotes[k] = (maker, size - traded)
            else:
                del quotes[k]
            traded -= min(traded, size)


def pump(port, count, delay, stop=None):
    flows = [orders(s) for s in range(len(BASE))]
    frames = [next(flow) for flow in flows]
    with socket.create_connection(("127.0.0.1", port), timeout=10) as sock:
        i = 0
        while (not count or i < count) and not (stop and stop.is_set()):
            sock.sendall(b"".join(frames))
            replies = receive(sock, REPLY.size * len(BASE))
            for s, reply in enumerate(REPLY.iter_unpack(replies)):
                frames[s] = flows[s].send((reply[1], reply[5], reply[6]))
            i += 1
            if i > 90 and delay:
                time.sleep(delay)


def start(exe, dest):
    proc = subprocess.Popen(
        [str(exe), "0", "3", "1", "1", "3"],
        env=dict(os.environ, FULCRUM_VANTAGE=str(dest)),
        stdout=subprocess.PIPE,
    )
    return proc, int(proc.stdout.readline())


def generate(exe, dest):
    with tempfile.TemporaryDirectory() as root:
        path = Path(root) / "stream"
        proc, port = start(exe, path)
        pump(port, 640, 0)
        if proc.wait(timeout=10):
            raise RuntimeError("Exchange failed")
        rows = [json.loads(line) for line in path.read_text().splitlines()]
        assert len(rows) == 641 * len(BASE)
        with dest.open("w") as out:
            for row in rows:
                row["t"] = row["n"] * 100_000  # fixed simulated time, microseconds
                print(json.dumps(row, separators=(",", ":")), file=out)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument(
        "--exchange", type=Path, default=Path("build/release/fulcrum_exchange")
    )
    cli.add_argument("--out", type=Path, default=Path("vantage/assets/sample.ndjson"))
    args = cli.parse_args()
    generate(args.exchange, args.out)
