"""Compare policies on identical event streams within each seed and market regime."""
import csv
import io
import math
from pathlib import Path
import random
import statistics
import subprocess
import tempfile

out = Path("out/evidence")
out.mkdir(parents=True, exist_ok=True)
exe = Path("build/release/fulcrum")
policies = ["0", "10", "30", "adaptive", "cost", "interval", "off"]
regimes = ["normal", "volatile", "thin", "jump", "wide", "delayed"]


def tape(path, seed, regime):
    market = random.Random(seed)
    flow = random.Random(seed + 10000)
    stock = 10000
    with path.open("w") as f:
        for i in range(180):
            t = 60000000000*i
            stock += round(market.gauss(0, 30 if regime == "volatile" else 9))
            if regime == "jump" and i == 90:
                stock -= 1000
            spread = 6 if regime == "wide" else 1
            size = 15 if regime == "thin" else 250
            print(t, i*2, "stock", (stock-spread)*100, (stock+spread)*100, size, sep=",", file=f)
            if i % 3 == 1:
                print(t+30000000000, i*2+1, flow.choice(["buy", "sell"]), 0, 0, 1, sep=",", file=f)


def study(path, policy, regime):
    raw = subprocess.check_output([exe, "study", path, policy, "50",
                                   "1000" if regime == "delayed" else "0"],
                                  text=True, stderr=subprocess.DEVNULL)
    rows = list(csv.DictReader(io.StringIO(raw)))
    duration = int(rows[-1]["time_ns"])
    weights = [int(b["time_ns"])-int(a["time_ns"]) for a, b in zip(rows,rows[1:])]
    def rms(key):
        return math.sqrt(sum(w*float(r[key])**2 for r, w in zip(rows, weights))/duration)
    traded = sum(abs(int(r["hedge_qty"])) for r in rows)
    return dict(pnl=float(rows[-1]["pnl"]), time_rms_delta=rms("delta"),
                time_rms_gamma=rms("gamma"), turnover=traded, fees=traded*.005,
                max_drawdown=max(float(r["drawdown"]) for r in rows),
                option_fills=sum(int(r["option_qty"])!=0 for r in rows))


with tempfile.TemporaryDirectory() as temp:
    path = Path(temp) / "tape.csv"
    records = []
    for regime in regimes:
        for seed in range(200, 212):
            tape(path, seed, regime)
            for policy in policies:
                records.append(dict(regime=regime, seed=seed, policy=policy, **study(path, policy, regime)))
with (out / "hedging.csv").open("w",newline="") as f:
    writer = csv.DictWriter(f,fieldnames=records[0].keys())
    writer.writeheader()
    writer.writerows(records)
with (out / "hedge-summary.csv").open("w",newline="") as f:
    writer = csv.writer(f)
    keys = list(records[0].keys())[3:]
    writer.writerow(["regime","policy",*keys,"pnl_sd","delta_change","paired_ci_halfwidth"])
    for regime in regimes:
        base = [r for r in records if r["regime"] == regime and r["policy"] == "0"]
        for p in policies:
            group = [r for r in records if r["regime"] == regime and r["policy"] == p]
            d = [r["time_rms_delta"] - b["time_rms_delta"] for r,b in zip(group,base)]
            writer.writerow([regime,p,*[statistics.mean(r[k] for r in group) for k in keys],
                             statistics.stdev(r["pnl"] for r in group),
                             statistics.mean(d), 2.201*statistics.stdev(d)/math.sqrt(len(d))])
