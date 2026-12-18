#!/usr/bin/env bash
# No global perf policy changes. Pin to the first CPU allowed by this cpuset.
set -euo pipefail
export LC_ALL=C
build=${1:-build/release}/bench
out=${2:-out/profile}
mkdir -p "$out"
cpu=$(python3 -c 'import os; print(min(os.sched_getaffinity(0)))')
run=(taskset -c "$cpu")
{ uname -smr; lscpu | grep -E 'Model name|Vendor ID'; echo "CPU $cpu"; } | tee "$out/platform.txt"
"${run[@]}" "$build/fulcrum_order_latency" | tee "$out/latency.csv"
if [[ -e /sys/bus/event_source/devices/cpu/type || -e /sys/bus/event_source/devices/cpu_core/type ]]; then
    echo "CPU PMU exposed" | tee -a "$out/platform.txt"
else
    echo "No CPU PMU in sysfs" | tee -a "$out/platform.txt"
fi
for iteration in {1..5}; do
    "${run[@]}" "$build/fulcrum_profile"
done | tee "$out/native.txt"
events=cycles,instructions,cache-references,cache-misses,branches,branch-misses
if command -v perf >/dev/null &&
   "${run[@]}" perf stat --all-user -x, -r 5 -e "$events" -- "$build/fulcrum_profile" 2>"$out/perf.csv" &&
   ! grep -Eq '<not |^Error|^WARNING' "$out/perf.csv" &&
   grep -Eq '^[0-9]+,.*,cycles' "$out/perf.csv"; then
    echo "Hardware counters"
    cat "$out/perf.csv"
else
    echo "Hardware counters unavailable or incomplete. Simulating caches and branches."
    cat "$out/perf.csv" 2>/dev/null || true
    "${run[@]}" valgrind --tool=cachegrind --cache-sim=yes --branch-sim=yes \
        --cachegrind-out-file="$out/cachegrind.out" "$build/fulcrum_profile" 2>&1 | grep -v '^reference_ticks=' | tee "$out/cachegrind.txt"
    cg_annotate --threshold=1 "$out/cachegrind.out" > "$out/annotation.txt"
fi
