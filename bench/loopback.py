"""Protocol integration tests and sequential loopback round-trip measurements."""
import argparse
import socket
import struct
import subprocess
import time
import tempfile
from pathlib import Path

REQUEST = struct.Struct("!BBHIQqI")
REPLY = struct.Struct("!BBHIQIIqqq")
EMPTY = -(1 << 63)


def receive(sock):
    data = bytearray()
    while len(data) < REPLY.size:
        chunk = sock.recv(REPLY.size - len(data))
        if not chunk:
            raise EOFError("incomplete acknowledgement")
        data.extend(chunk)
    return REPLY.unpack(data)


def check(condition):
    if not condition:
        raise ValueError("unexpected exchange response")


def exercise(port, rounds):
    def connect():
        client = socket.create_connection(("127.0.0.1", port), timeout=5)
        client.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        return client

    with connect() as sock:
        # A truncated message must never place an order.
        sock.sendall(REQUEST.pack(1, 1, 0, 0, 1, 101, 5)[:-1])
    with connect() as sock:
        sock.sendall(REQUEST.pack(2, 1, 0, 0, 1, 101, 5))
        check(not sock.recv(1))
    with connect() as sock:
        bid = REQUEST.pack(1, 1, 0, 1, 1, 101, 5)
        sock.sendall(bid[:7])
        sock.sendall(bid[7:] + bid + REQUEST.pack(1, 2, 0, 2, 2, 100, 2))
        check(receive(sock) == (1, 0, 0, 1, 1, 0, 5, EMPTY, 101, EMPTY))
        check(receive(sock)[1] == 1)
        check(receive(sock) == (1, 0, 0, 2, 2, 2, 0, 101, 101, EMPTY))
        for action, symbol, status in [(3, 1, 2), (3, 2, 4), (9, 0, 1), (3, 0, 0)]:
            sock.sendall(REQUEST.pack(1, action, symbol, 3, 1, 0, 0))
            check(receive(sock)[1] == status)
        groups = {"insert": [], "modify": [], "cancel": []}
        for i in range(500 + rounds):
            for name, action, price, qty in (("insert", 1, 101, 5), ("modify", 4, 102, 3),
                                             ("cancel", 3, 0, 0)):
                packet = REQUEST.pack(1, action, 0, i, i, price, qty)
                start = time.perf_counter_ns()
                sock.sendall(packet)
                reply = receive(sock)
                elapsed = time.perf_counter_ns() - start
                check(reply == (1, 0, 0, i, i, 0, qty, EMPTY, price or EMPTY, EMPTY))
                if i >= 500:
                    groups[name].append(elapsed)
    print("operation,samples,p50_ns,p95_ns,p99_ns,p999_ns,max_ns")
    for name, group in groups.items():
        group.sort()
        print(name, len(group), *(group[(len(group)*q-1)//1000]
                                  for q in (500, 950, 990, 999, 1000)), sep=",")


def check_shards(exe):
    with subprocess.Popen([exe, "0", "2", "1", "2", "4"], stdout=subprocess.PIPE,
                          text=True) as server:
        try:
            port = int(server.stdout.readline())
            with socket.create_connection(("127.0.0.1", port), timeout=5) as sock:
                sock.sendall(b"".join(REQUEST.pack(1, action, sym, i, oid, px, qty)
                                      for i, (action, sym, oid, px, qty) in enumerate([
                                          (1, 0, 1, 100, 5), (2, 1, 1, 90, 4),
                                          (2, 0, 2, 99, 2), (4, 1, 1, 88, 8)])))
                check(receive(sock) == (1, 0, 0, 0, 1, 0, 5, EMPTY, 100, EMPTY))
                check(receive(sock) == (1, 0, 1, 1, 1, 0, 4, EMPTY, EMPTY, 90))
                check(receive(sock) == (1, 0, 0, 2, 2, 2, 0, 100, 100, EMPTY))
                check(receive(sock) == (1, 0, 1, 3, 1, 0, 8, EMPTY, EMPTY, 88))
            check(server.wait(timeout=10) == 0)
        finally:
            if server.poll() is None:
                server.terminate()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe")
    parser.add_argument("--rounds", type=int, default=10000)
    parser.add_argument("--durable", action="store_true",
                        help="commit each measured request to a temporary journal")
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("rounds must be positive")
    check_shards(args.exe)
    with tempfile.TemporaryDirectory() as directory:
        argv = [args.exe, "0", "2", "3"]
        if args.durable:
            argv += ["1", "1", str(Path(directory)/"bench.sqlite"), "1000"]
        with subprocess.Popen(argv, stdout=subprocess.PIPE, text=True) as server:
            try:
                exercise(int(server.stdout.readline()), args.rounds)
                check(server.wait(timeout=10) == 0)
            finally:
                if server.poll() is None:
                    server.terminate()
