"""One-minute risk estimates on a Fulcrum portfolio. Supply two same-session LOBSTER ZIPs."""
import argparse
import csv
import hashlib
import io
import json
import zipfile
from pathlib import Path
import subprocess

import numpy as np
from scipy.special import ndtr, ndtri

OUT = Path("out/evidence")
OUT.mkdir(exist_ok=True, parents=True)
EXE = Path("build/release/fulcrum")


def synchronized_midpoints(path, times):
    with zipfile.ZipFile(path) as archive:
        def read(kind, columns):
            name, = [x for x in archive.namelist() if f"_{kind}_" in x and x.endswith(".csv")]
            with archive.open(name) as raw:
                return np.loadtxt(raw, delimiter=",", usecols=columns)
        stamps = read("message", [0])
        quotes = read("orderbook", [0, 2])
    if len(stamps) != len(quotes) or np.any(np.diff(stamps) < 0):
        raise ValueError("misaligned feed")
    indices = np.searchsorted(stamps, times, side="right") - 1
    if min(indices) < 0 or np.max(times-stamps[indices]) > 60:
        raise ValueError("missing or stale observations")
    ask, bid = quotes[indices].T
    if np.any((bid <= 0) | (ask <= bid) | (ask >= 9999999999)):
        raise ValueError("unusable quote")
    return (ask+bid) / 20000


def tail(loss, alpha):
    x = np.sort(loss)
    mass = len(x)*(1-alpha)
    weights = np.clip(mass-np.arange(len(x)), 0, 1)
    return dict(var=float(x[int(np.ceil(alpha*len(x))) - 1]), es=float(x[::-1] @ weights / mass))


def portfolio(session):
    for command in ["portfolio", "positions", "trades"]:
        text = subprocess.check_output([EXE, command, session], text=True)
        (OUT / (command + ".csv")).write_text(text)
    rows = list(csv.DictReader(io.StringIO((OUT / "positions.csv").read_text())))
    final = [r for r in rows if r["event"] == rows[-1]["event"]]
    return final


def revalue(positions, shocks, dt, vol_bump=0, rate_bump=0):
    total = np.zeros(len(shocks))
    linear = total.copy()
    quadratic = total.copy()
    for r in positions:
        s, k, v, t, rate, q, mark, delta, gamma, theta, qty, multiplier = map(
            lambda key: float(r[key]), ["spot","strike","vol","expiry","rate","yield","mark",
                                         "delta","gamma","theta","qty","multiplier"])
        units = qty * multiplier
        ds = s * shocks[:, int(r["factor"])]
        linear += units * (ds*delta + dt*theta)
        quadratic += units * (ds*delta + ds*ds*gamma/2 + dt*theta +
                              vol_bump*float(r["vega"]) + rate_bump*float(r["rho"]))
        spot = s+ds
        if not k:
            value = spot
        else:
            t -= float(r["time_ns"])/(365*86400*1e9) + dt
            v, rate = max(v+vol_bump, 1e-6), rate+rate_bump
            if t <= 0 or min(spot) <= 0:
                raise ValueError("shock outside model domain")
            sign = 1 if r["right"] == "call" else -1
            width = v*np.sqrt(t)
            d1 = (np.log(spot/k)+(rate-q)*t)/width + width/2
            value = sign*(spot*np.exp(-q*t)*ndtr(sign*d1) -
                          k*np.exp(-rate*t)*ndtr(sign*(d1-width)))
        total += units * (value-mark)
    return -total, -linear, -quadratic


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archives", nargs="*", type=Path)
    p.add_argument("--portfolio", default="examples/portfolio.txt")
    p.add_argument("--confidence", type=float, default=.95)
    p.add_argument("--minutes", type=int, default=1)
    p.add_argument("--seed", type=int, default=237)
    args = p.parse_args()
    if not 0 < args.confidence < 1 or not 1 <= args.minutes <= 30:
        p.error("invalid horizon or confidence")
    positions = portfolio(args.portfolio)
    rng = np.random.default_rng(args.seed)
    if args.archives:
        if len(args.archives) != 2:
            p.error("supply exactly two same-day archives")
        grid = np.arange(34260, 57601, 60*args.minutes)
        midpoint = np.column_stack([synchronized_midpoints(f, grid) for f in args.archives])
        returns = midpoint[1:] / midpoint[:-1] - 1
        source = [hashlib.sha256(f.read_bytes()).hexdigest() for f in args.archives]
    else:
        source = "synthetic"
        returns = rng.multivariate_normal([0, 0], np.array([[1,.4],[.4,1.2]])*1e-6*args.minutes, 1000)
    if {int(r["factor"]) for r in positions} != {0,1}:
        raise ValueError("study requires two factors")
    alpha = args.confidence
    dt = args.minutes / (365*24*60)
    cov = np.cov(returns.T)
    corr = np.corrcoef(returns.T)
    exposures = np.zeros(2)
    for r in positions:
        exposures[int(r["factor"])] += np.prod([float(r[k]) for k in ("delta","spot","qty","multiplier")])
    full, linear, quad = revalue(positions, returns, dt)
    assert abs(revalue(positions, np.zeros((1,2)), 0)[0][0]) < 1e-7
    mu, sd = float(linear.mean()), np.sqrt(exposures @ cov @ exposures)
    z = ndtri(alpha)
    simulated = rng.multivariate_normal(returns.mean(axis=0), cov, 50000)
    simulated_loss = revalue(positions, simulated, dt)[0]
    weights = np.abs(exposures)
    ewma = returns[0]**2
    for x in returns[1:]:
        ewma = .94*ewma + .06*x*x
    results = dict(source=source, seed=args.seed, minutes=args.minutes, observations=len(returns),
                   confidence=alpha, expected_tail_observations=(1-alpha)*len(returns),
                   covariance=cov.tolist(), correlation=corr.tolist(),
                   sample_vol=np.sqrt(np.diag(cov)).tolist(),
                   realized_vol=np.sqrt(np.sum(np.log1p(returns)**2,axis=0)).tolist(),
                   ewma_vol=np.sqrt(ewma).tolist(), dollar_delta=exposures.tolist(),
                   concentration=(weights/weights.sum()).tolist() if weights.sum() else [0,0],
                   portfolio_dollar_vol=sd, historical=tail(full,alpha),
                   linear=tail(linear,alpha), monte_carlo=tail(simulated_loss,alpha),
                   gaussian=dict(var=mu+sd*z, es=mu+sd*np.exp(-z*z/2)/np.sqrt(2*np.pi)/(1-alpha)),
                   delta_gamma_rmse=np.sqrt(np.mean((quad-full)**2)),
                   delta_rmse=np.sqrt(np.mean((linear-full)**2)))
    stress = {}
    for name, shock, vol, rate in [('crash',[-.20,-.15],.15,-.01),('rally',[.1,.1],-.05,0),
                                    ('rates',[0,0],0,.02),('divergence',[.1,-.1],.05,0)]:
        value, _, approx = revalue(positions, np.array([shock]), 0, vol, rate)
        stress[name] = dict(loss=value[0], delta_gamma_loss=approx[0])
    sigma = np.sqrt(np.diag(cov))
    for rho in [-.9, .9]:
        stressed = np.outer(sigma,sigma) * [[1,rho],[rho,1]]
        stress["corr_"+str(rho)] = dict(dollar_vol=np.sqrt(exposures@stressed@exposures))
    results["stress"] = stress
    # Verify the exact sparse quadratic update, including both covariance columns.
    w = exposures.copy()
    y = cov @ w
    v = w @ y
    max_diff = 0
    for i in range(10000):
        j = i % len(w)
        d = rng.normal() * 100
        v += 2*d*y[j] + d*d*cov[j,j]
        y += d*cov[:,j]
        w[j] += d
        max_diff = max(max_diff, abs(v-w@cov@w))
    assert max_diff < 1e-6
    results["max_variance_residual"] = max_diff
    (OUT/"risk.json").write_text(json.dumps(results, indent=2, allow_nan=False))
    print(len(returns), results["historical"], results["monte_carlo"])


if __name__ == "__main__":
    main()
