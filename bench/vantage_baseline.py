"""Compare the original and current matching paths with identical sharded workloads."""

import csv
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as folder:
    folder = Path(folder)
    baseline = subprocess.check_output(
        ["git", "show", "d788c0b:src/exchange.cpp"], cwd=root
    )
    (folder / "original.cpp").write_bytes(baseline)
    for target, source in [
        ("original", folder / "original.cpp"),
        ("vantage", root / "src/exchange.cpp"),
    ]:
        subprocess.run(
            [
                "c++",
                "-std=c++20",
                "-pthread",
                "-O3",
                "-DNDEBUG",
                "-march=native",
                "-Iinclude",
                "bench/sharded.cpp",
                "src/sharded.cpp",
                "src/book.cpp",
                str(source),
                "-o",
                str(folder / target),
            ],
            check=True,
            cwd=root,
        )
    out = csv.writer(sys.stdout, lineterminator="\n")
    out.writerow(["pair", "version", "workers", "median_requests_per_second"])
    for i in range(12):
        for target in (
            ["original", "vantage"] if i % 2 == 0 else ["vantage", "original"]
        ):
            data = list(
                csv.DictReader(
                    subprocess.check_output([folder / target], text=True).splitlines()
                )
            )
            for workers in (1, 2, 4):
                rate = statistics.median(
                    float(r["requests_per_second"])
                    for r in data
                    if int(r["workers"]) == workers
                )
                out.writerow([i, target, workers, int(rate)])
