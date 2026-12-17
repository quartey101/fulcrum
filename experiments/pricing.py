"""Independent pricing checks and seeded convergence results. Run from repository root."""
import csv
from itertools import product
import io
from pathlib import Path
import subprocess

import numpy as np
import QuantLib as ql

EXE = Path("build/release/fulcrum")
OUT = Path("out/evidence")
OUT.mkdir(parents=True, exist_ok=True)
today = ql.Date(2, 1, 2025)
ql.Settings.instance().evaluationDate = today
dc = ql.Actual365Fixed()


def oracle(spot, right, strike, days, rate, yield_, vol):
    def curve(r):
        return ql.YieldTermStructureHandle(ql.FlatForward(today, r, dc))
    process = ql.BlackScholesMertonProcess(
        ql.QuoteHandle(ql.SimpleQuote(spot)), curve(yield_), curve(rate),
        ql.BlackVolTermStructureHandle(ql.BlackConstantVol(today, ql.NullCalendar(), vol, dc)))
    payoff = ql.PlainVanillaPayoff(ql.Option.Call if right == "call" else ql.Option.Put, strike)
    opt = ql.VanillaOption(payoff, ql.EuropeanExercise(today + days))
    opt.setPricingEngine(ql.AnalyticEuropeanEngine(process))
    return [opt.NPV(), opt.delta(), opt.gamma(), opt.theta(), opt.vega(), opt.rho()]


cases = list(product([85, 100, 115], ["call", "put"], [100], [7, 90, 365],
                     [-0.01, 0.05], [0, 0.025], [0.15, 0.4]))
grid = "".join(" ".join(map(str, case)) + "\n" for case in cases)
out = subprocess.check_output([EXE, "grid"], input=grid, text=True)
rows = list(csv.DictReader(io.StringIO(out)))
assert len(rows) == len(cases)
keys = ["price", "delta", "gamma", "theta", "vega", "rho"]
with (OUT / "quantlib.csv").open("w", newline="") as f:
    writer = csv.writer(f)
    writer.writerow(["spot", "right", "strike", "days", "rate", "yield", "vol",
                     *[key + "_abs_error" for key in keys], "tree_abs_error", "american"])
    errors = []
    for case, row in zip(cases, rows):
        expected = oracle(*case)
        diff = np.abs(np.array([float(row[k]) for k in keys]) - expected)
        errors.append(diff)
        writer.writerow([*case, *diff, abs(float(row["tree"]) - expected[0]), row["american"]])
        assert float(row["american"]) >= float(row["tree"]) - 1e-8
print(ql.__version__, len(cases), "max errors", np.max(errors, axis=0), flush=True)
assert np.max(errors) < 1e-8

reference = oracle(100, "call", 100, 365, 0.05, 0, 0.2)[0]
with (OUT / "convergence.csv").open("w", newline="") as f:
    writer = csv.writer(f)
    writer.writerow(["paths", "method", "replicates", "bias", "rmse", "coverage", "mean_se"])
    for n, method in product([1024, 4096, 16384, 65536], ["plain", "paired"]):
        estimates = []
        for seed in range(30):
            raw = subprocess.check_output([EXE, "monte-carlo", str(n), "2", "12", str(seed),
                                           "european", method], text=True)
            estimates.append(list(map(float, raw.splitlines()[1].split(","))))
        price, se, low, high = np.asarray(estimates).T
        error = price - reference
        writer.writerow([n, method, len(price), error.mean(), np.sqrt(np.mean(error**2)),
                         ((low <= reference) & (high >= reference)).mean(), se.mean()])
