"""Reproduce the study from a release build. No downloads or network access."""
import argparse
import csv
import hashlib
import importlib.metadata
import json
from pathlib import Path
import platform
import shutil
import subprocess
import sys


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def command(*args, output=None):
    print(" ".join(map(str, args)), flush=True)
    if output:
        with output.open("w") as f:
            subprocess.run(args, stdout=f, check=True)
    else:
        subprocess.run(args, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archives", nargs=2, type=Path, metavar=("AAPL", "MSFT"))
    parser.add_argument("--skip-bench", action="store_true")
    args = parser.parse_args()
    out = Path("out/evidence")
    out.mkdir(exist_ok=True, parents=True)
    exe = Path("build/release/fulcrum")
    if not exe.is_file():
        parser.error("run cmake --workflow --preset release first")
    for name in ("pricing", "volatility", "risk", "hedging", "neural"):
        extras = args.archives if name == "risk" and args.archives else []
        command(sys.executable, f"experiments/{name}.py", *extras)
    command(exe, "portfolio", "examples/hedge.txt", output=out/"gamma-hedge.csv")
    command(sys.executable, "tools/research.py", "--evidence", out)
    if shutil.which("node"):
        command("node", "tests/report_test.cjs", "out/research/Fulcrum.html")
    if not args.skip_bench:
        bench = exe.parent / "bench"
        for name in ("architecture", "latency", "reprice"):
            command(bench / ("fulcrum_"+name), output=out/(name+".csv"))
        command(bench/"fulcrum_bench", "--benchmark_min_time=0.01s", output=out/"benchmark.txt")
        with (out/"reprice.csv").open() as f:
            comparisons = list(csv.DictReader(f))
        if len(comparisons) != 80 or max(float(x["max_error"]) for x in comparisons) > 1e-5:
            raise ValueError("incomplete or inconsistent benchmark")
    source = {}
    for folder in ("src","tools","bench","include","examples","tests","experiments","cmake"):
        for path in sorted(Path(folder).rglob("*")):
            if path.is_file() and "__pycache__" not in path.parts and not path.name.startswith("."):
                source[str(path)] = digest(path)
    for path in map(Path, ["CMakeLists.txt","CMakePresets.json"]):
        source[str(path)] = digest(path)
    manifest = dict(platform=platform.platform(), machine=platform.machine(),
                    python=platform.python_version(), seeds=dict(replay=165, hedge=[200,211],
                    labels=[101,202,303,404], neural=42, quantlib_grid="fixed", risk=237,
                    convergence=[0,29]), build="release", binary_sha256=digest(exe),
                    packages={n:importlib.metadata.version(n) for n in ("numpy","scipy","QuantLib","torch")},
                    archives=[digest(f) for f in args.archives or []], sources=source,
                    compiler=subprocess.check_output(["c++","--version"],text=True).splitlines()[0],
                    benchmarks_run=not args.skip_bench)
    (out/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")


if __name__ == "__main__":
    main()
