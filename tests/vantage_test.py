"""Independent checks of capture, replay deltas, maker fills and ITCH depth."""

import json
import os
import socket
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "vantage"))
from feed import MARKET, REPLY, REQUEST, generate, receive

exchange, itch = sys.argv[1:]


def reconstruct(rows):
    depth = {}
    for n, row in enumerate(rows):
        assert row["n"] == n
        for s, p, q in row.get("d", []):
            if q:
                depth[s, p] = q
            else:
                depth.pop((s, p), None)
        if n % 64 == 0:
            assert depth == {(s, p): q for s, p, q in row["snap"]}
        yield depth.copy()


with tempfile.TemporaryDirectory() as d:
    path = Path(d) / "test.ndjson"
    generate(exchange, path)
    assert path.read_bytes() == (root / "vantage/assets/sample.ndjson").read_bytes()
    sample = [json.loads(l) for l in path.read_text().splitlines()]
    for symbol in range(3):
        rows = [e for e in sample if e["s"] == symbol]
        assert len(list(reconstruct(rows))) == 641
    path.unlink()
    # Exercise same-price priority, an invalid request, resting remainder and expiry.
    requests = [
        (2, 1, 101, 10),
        (2, 2, 101, 4),
        (1, 3, MARKET, 5),
        (4, 1, 101, 8),
        (1, 4, 101, 5),
        (4, 1, 103, 3),
        (3, 7, 0, 0),
        (1, 5, 104, 6),
        (3, 5, 0, 0),
        (2, 6, MARKET, 3),
        (1, 2**64 - 1, 10, 3),
        (1, 2**64 - 1, 11, 3),
    ]
    proc = subprocess.Popen(
        [exchange, "0", "2", "1", "2", str(len(requests))],
        env=dict(os.environ, FULCRUM_VANTAGE=str(path)),
        stdout=subprocess.PIPE,
    )
    with socket.create_connection(
        ("127.0.0.1", int(proc.stdout.readline())), timeout=5
    ) as sock:
        sock.sendall(
            b"".join(REQUEST.pack(1, a, 0, 9, i, p, q) for a, i, p, q in requests)
        )
        replies = list(REPLY.iter_unpack(receive(sock, len(requests) * REPLY.size)))
    assert proc.wait(timeout=10) == 0
    rows = [
        json.loads(l) for l in path.read_text().splitlines() if l.startswith('{"s":0,')
    ]
    states = list(reconstruct(rows))
    assert rows[5]["fills"] == [["2", 101, 4], ["1", 101, 1]]
    assert states[6] == states[7] == {(-1, 103): 3}
    assert states[8] == {(1, 104): 3} and not states[9]
    assert rows[10]["expired"] == 3
    assert rows[11]["id"] == str(2**64 - 1) and rows[12]["status"] == 1
    assert len(rows) == len(replies) + 1
    for r, reply in zip(rows[1:], replies):
        assert (r["status"], sum(f[2] for f in r["fills"]), r["left"]) == reply[
            1:2
        ] + reply[5:7]
    # Cross the ring boundary at a non-divisor batch size, including a wrap
    # in the middle of a batch. Deterministically pace the writer for sanitizers.
    path.unlink()
    batch = 513
    proc = subprocess.Popen(
        [exchange, "0", "1", "1", "1", str(batch)],
        env=dict(os.environ, FULCRUM_VANTAGE=str(path)),
        stdout=subprocess.PIPE,
    )
    with socket.create_connection(
        ("127.0.0.1", int(proc.stdout.readline())), timeout=15
    ) as sock:
        for i in range(130):
            sock.sendall(REQUEST.pack(1, 3, 0, i, 17, 0, 0) * batch)
            receive(sock, REPLY.size * batch)
            if i in (40, 85):
                import time

                until = time.monotonic() + 15
                while path.stat().st_size < 90 * batch * i and time.monotonic() < until:
                    time.sleep(0.01)
    assert proc.wait(timeout=15) == 0
    with path.open() as stream:
        for n, line in enumerate(stream):
            e = json.loads(line)
            assert e["n"] == n and (not n or e["tag"] == (n - 1) // batch)
    assert n == 130 * batch
    observed = subprocess.check_output(
        [itch, root / "tests/golden/demo.bin", "DEMO"], text=True
    )
    rows = [json.loads(l) for l in observed.splitlines()]
    states = list(reconstruct(rows))
    assert states[2] == {(1, 999900): 54, (-1, 1000100): 65}
    assert len(states) > 64
