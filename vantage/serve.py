"""Serve only the local desk and a read-only stream of committed capture lines."""

import argparse
import subprocess
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit

from feed import pump, start


def handler(report, path):
    class Desk(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.headers.get("Host") not in {
                f"{name}:{self.server.server_port}"
                for name in ("localhost", "127.0.0.1")
            }:
                self.send_error(403)
                return
            route = urlsplit(self.path).path
            if route == "/favicon.ico":
                self.send_response(204)
                self.end_headers()
            elif route in ("/", "/Fulcrum.html"):
                page = report.read_bytes()
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(page)))
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                self.wfile.write(page)
            elif route == "/events" and path.is_file():
                self.send_response(200)
                self.send_header("Content-Type", "text/event-stream")
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                try:
                    self.follow()
                except (BrokenPipeError, ConnectionResetError, TimeoutError):
                    pass
            else:
                self.send_error(404)

        def follow(self):
            self.connection.settimeout(5)
            with path.open("rb") as stream:
                partial = b""
                last = time.monotonic()
                inode = path.stat().st_ino
                while True:
                    block = stream.read(128 * 1024)
                    if block:
                        *records, partial = (partial + block).split(b"\n")
                        if records:
                            self.wfile.write(
                                b"data: " + b"\ndata: ".join(records) + b"\n\n"
                            )
                            last = time.monotonic()
                    else:
                        if time.monotonic() - last > 2:
                            stat = path.stat()
                            if stat.st_ino != inode or stat.st_size < stream.tell():
                                return
                            self.wfile.write(b": heartbeat\n\n")
                            last = time.monotonic()
                        time.sleep(0.003)

    return Desk


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--report", type=Path, default=Path("out/research/Fulcrum.html"))
    ap.add_argument(
        "--exchange", type=Path, default=Path("build/release/fulcrum_exchange")
    )
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument(
        "--follow", type=Path, help="Read a running exchange's FULCRUM_VANTAGE file"
    )
    ap.add_argument(
        "--open", action="store_true", help="Open Vantage in the default browser"
    )
    args = ap.parse_args()
    if not args.report.exists():
        ap.error(
            "Generate the desk with python3 tools/research.py --evidence examples/evidence"
        )
    log = args.follow or Path(f"out/vantage/session-{time.time_ns()}.ndjson")
    server = ThreadingHTTPServer(("127.0.0.1", args.port), handler(args.report, log))
    proc = None
    if not args.follow:
        log.parent.mkdir(parents=True, exist_ok=True)
        proc, port = start(args.exchange, log)
        stop = threading.Event()
        producer = threading.Thread(
            target=pump, args=(port, 0, 0.045, stop), daemon=True
        )
        producer.start()
    url = f"http://127.0.0.1:{server.server_port}/?stream#vantage"
    print(url, log, flush=True)
    if args.open:
        import webbrowser

        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        if proc:
            stop.set()
            producer.join(timeout=3)
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.terminate()
                proc.wait()
