"""Stream a full TotalView session, publishing a tape only after all checks pass."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("feed", type=Path)
    parser.add_argument("symbol")
    parser.add_argument("output", type=Path)
    parser.add_argument("--exe", type=Path, default=Path("build/release/fulcrum"))
    parser.add_argument("--sha256", help="expected checksum of the input file")
    args = parser.parse_args()
    if args.feed.resolve() == args.output.resolve():
        parser.error("input and output must differ")
    checksum = digest(args.feed)
    if args.sha256 and args.sha256.lower() != checksum:
        parser.error("feed checksum mismatch")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.output.parent) as temp:
        tape = Path(temp) / "tape.csv"
        start = time.monotonic()
        with args.feed.open("rb") as src, tape.open("wb") as dst:
            command = [args.exe, "itch-day", args.symbol]
            if args.feed.suffix == ".gz":
                with subprocess.Popen(["gzip", "-dc"], stdin=src, stdout=subprocess.PIPE) as gz:
                    try:
                        result = subprocess.run(command, stdin=gz.stdout, stdout=dst,
                                                stderr=subprocess.PIPE, text=True)
                    finally:
                        gz.stdout.close()
            else:
                gz = None
                result = subprocess.run(command, stdin=src, stdout=dst,
                                        stderr=subprocess.PIPE, text=True)
        if result.returncode:
            raise SystemExit(result.stderr)
        if gz and gz.returncode:
            raise SystemExit("gzip stream failed integrity check")
        elapsed = time.monotonic() - start
        stats = json.loads(result.stderr)
        stats.update(symbol=args.symbol, input_sha256=checksum, output_sha256=digest(tape),
                     seconds=elapsed, frames_per_second=stats["frames"] / elapsed)
        os.replace(tape, args.output)
        print(json.dumps(stats, indent=2))


if __name__ == "__main__":
    main()
