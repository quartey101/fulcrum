#!/usr/bin/env python3
"""Run on a reserved, isolated Linux core. Never change system policy."""
import argparse
import csv
from datetime import datetime, timezone
import hashlib
import io
import json
import os
from pathlib import Path
import platform
import statistics
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
CPU = Path("/sys/devices/system/cpu")
EVENTS = ("cycles", "instructions", "cache-references", "cache-misses", "branches",
          "branch-misses")


def cpus(spec):
    result = set()
    for item in spec.strip().split(","):
        if item:
            lo, _, hi = item.partition("-")
            result.update(range(int(lo), int(hi or lo) + 1))
    return result


def preflight(cpu):
    if sys.platform != "linux":
        raise ValueError("physical Linux required")
    probe = subprocess.run(["systemd-detect-virt"], capture_output=True, text=True)
    if probe.returncode != 1 or probe.stdout.strip() != "none":
        raise ValueError("virtualization detected or host type unknown")
    if "hypervisor" in Path("/proc/cpuinfo").read_text().split():
        raise ValueError("hypervisor flag present")
    if cpu not in os.sched_getaffinity(0) or cpu not in cpus((CPU/"isolated").read_text()):
        raise ValueError("select an accessible isolated CPU")
    topology = CPU / f"cpu{cpu}/topology"
    siblings = cpus((topology/"thread_siblings_list").read_text())
    if (siblings & cpus((CPU/"online").read_text())) != {cpu}:
        raise ValueError("use a physical core with no online SMT sibling")
    os.sched_setaffinity(0, {cpu})
    if os.sched_getaffinity(0) != {cpu}:
        raise ValueError("CPU affinity failed")
    gov = CPU / f"cpu{cpu}/cpufreq/scaling_governor"
    return dict(cpu=cpu, kernel=platform.release(), machine=platform.machine(),
                governor=gov.read_text().strip() if gov.exists() else "unknown",
                siblings=sorted(siblings), virtualization=probe.stdout.strip())


def parse_perf(output):
    counters = {}
    for row in csv.reader(io.StringIO(output)):
        if len(row) < 5:
            continue
        key = row[2].split(":")[0]
        if key in EVENTS:
            if not row[0].isdigit() or not 99 <= float(row[4]) <= 100:
                raise ValueError(f"{key} unavailable or multiplexed")
            counters[key] = int(row[0])
    if set(counters) != set(EVENTS) or not counters["cycles"] or not counters["instructions"]:
        raise ValueError("incomplete CPU counters")
    return counters


def run(args):
    env = dict(os.environ, LC_ALL="C")
    metadata = preflight(args.cpu)
    output = args.out
    output.mkdir(parents=True, exist_ok=False)
    binaries = [args.build/"bench"/f"fulcrum_{name}" for name in ("order_latency", "profile")]
    metadata.update(utc=datetime.now(timezone.utc).isoformat(),
                    binaries={p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in binaries},
                    cpu_info=subprocess.check_output(["lscpu"], text=True, env=env))
    (output/"host.json").write_text(json.dumps(metadata, indent=2))
    measurements = []
    for rep in range(7):
        latency = subprocess.check_output([binaries[0]], text=True, env=env)
        (output/f"latency-{rep}.csv").write_text(latency)
        counts = {}
        # Separate pairs avoid scaling multiplexed measurements on small PMUs.
        for i in range(0, len(EVENTS), 2):
            path = output/f"perf-{rep}-{i}.csv"
            result = subprocess.check_output(
                ["perf", "stat", "--all-user", "--no-big-num", "-x,", "-o", path,
                 "-e", ",".join(EVENTS[i:i+2]), "--", binaries[1]], text=True, env=env)
            if "iterations=250000 checksum=750000" not in result:
                raise ValueError("profile checksum mismatch")
            counts[i] = path.read_text()
        measurements.append(parse_perf("\n".join(counts.values())))
    report = dict(repetitions=measurements, median={
        k: statistics.median(m[k] for m in measurements) for k in EVENTS})
    (output/"hardware.json").write_text(json.dumps(report, indent=2)+"\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cpu", type=int, required=True)
    parser.add_argument("--build", type=Path, default=ROOT/"build/release")
    parser.add_argument("--out", type=Path, required=True)
    try:
        run(parser.parse_args())
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        raise SystemExit(f"Benchmark incomplete. {exc}")
