"""Run the same order benchmark against a git revision and the working tree."""

import argparse
import csv
import hashlib
import io
import os
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FILES = ("src/book.cpp", "include/fulcrum/book.hpp", "include/fulcrum/types.hpp",
         "include/fulcrum/fixed_index.hpp")
TAPE = ROOT / "bench/order_latency.cpp"


def build(folder, label, compiler, rev=None):
    dest = folder / label
    source = ROOT
    if rev:
        source = folder / "baseline-src"
        for name in FILES:
            target = source / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(subprocess.check_output(
                ["git", "show", f"{rev}:{name}"], cwd=ROOT))
    digest = hashlib.sha256()
    for path in [TAPE, *(source / name for name in FILES)]:
        digest.update(path.read_bytes())
    print(label, "input SHA256", digest.hexdigest(), file=sys.stderr)
    subprocess.run([compiler, "-std=c++20", "-O3", "-DNDEBUG", "-march=native",
                    "-I", source / "include", TAPE, source / "src/book.cpp",
                    "-o", dest], check=True)
    return dest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", default="ea6e6c6c6c93e01a2cc9ad0b99b1c3173cbbc645")
    parser.add_argument("--compiler", default=os.getenv("CXX", "clang++"))
    parser.add_argument("--pairs", type=int, default=8)
    args = parser.parse_args()
    if args.pairs < 1:
        parser.error("at least one pair is required")
    subprocess.run([args.compiler, "--version"], stdout=sys.stderr, check=True)
    print("baseline", args.baseline, file=sys.stderr)
    rows = []
    with tempfile.TemporaryDirectory() as tmp:
        binaries = [build(Path(tmp), "before", args.compiler, args.baseline),
                    build(Path(tmp), "after", args.compiler)]
        for pair in range(1, args.pairs + 1):
            for binary in binaries:
                output = subprocess.check_output([binary], text=True)
                for row in csv.DictReader(io.StringIO(output)):
                    rows.append(dict(pair=pair, version=binary.name, **row))
            binaries.reverse()
    writer = csv.DictWriter(sys.stdout, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    print("Medians across runs, ns/op (batches of 16 and 128 measure block averages)", file=sys.stderr)
    print("version operation batch p50 p95 p99 p99.9 max zeros", file=sys.stderr)
    keys = ("version", "operation", "batch")
    groups = {}
    for row in rows:
        groups.setdefault(tuple(row[k] for k in keys), []).append(row)
    for key, group in groups.items():
        if len(group) != args.pairs:
            raise ValueError(f"incomplete run for {key}")
        values = [statistics.median(float(r[q]) for r in group)
                  for q in ("p50_ns", "p95_ns", "p99_ns", "p999_ns", "max_ns", "zero_samples")]
        print(*key, *(f"{v:.2f}" for v in values), file=sys.stderr)


if __name__ == "__main__":
    main()
