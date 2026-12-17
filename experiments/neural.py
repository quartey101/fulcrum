"""Learn a normalized, monthly arithmetic Asian call. Offline CPU experiment only."""
import json
import time
from pathlib import Path

import numpy as np
import torch
from scipy.interpolate import LinearNDInterpolator
from torch import nn

out = Path("out/evidence")
out.mkdir(exist_ok=True, parents=True)
torch.set_num_threads(1)
torch.manual_seed(42)
torch.use_deterministic_algorithms(True)
rng = np.random.default_rng(42)
bounds = np.array([[0.80, 1.20], [0.10, 0.50]])
times = np.arange(1, 13) / 12
rate = .05


def labels(x, seed, count):
    # Common random numbers within each split. Different shocks across splits.
    r = np.random.default_rng(seed)
    w = np.cumsum(r.normal(size=(count // 2, 12)), axis=1) / np.sqrt(12)
    y, uncertainty = [], []
    for m, vol in x:
        drift = (rate - vol * vol / 2) * times
        def payoff(z):
            avg = np.exp(drift + z * vol).mean(axis=1)
            return 100 * np.exp(-rate) * np.maximum(m * avg - 1, 0)
        samples = (payoff(w) + payoff(-w)) / 2
        y.append(samples.mean())
        uncertainty.append(samples.std(ddof=1) / np.sqrt(len(samples)))
    return np.array(y), np.array(uncertainty)


def scale(x):
    return 2 * (x - bounds[:, 0]) / np.ptp(bounds, axis=1) - 1


def features(x):
    return np.polynomial.chebyshev.chebvander2d(*scale(x).T, [6, 6])


def tensor(x):
    return torch.as_tensor(scale(x), dtype=torch.float32)


train = np.vstack((rng.uniform(*bounds.T, (764, 2)), np.array([[x, y] for x in bounds[0] for y in bounds[1]])))
valid = rng.uniform(*bounds.T, (128, 2))
test = rng.uniform(*bounds.T, (192, 2))
ood = np.column_stack((rng.uniform(1.21, 1.4, 32), rng.uniform(.51, .7, 32)))
y, _ = labels(train, 101, 4096)
vy, _ = labels(valid, 202, 8192)
ty, se = labels(test, 303, 32768)
oy, _ = labels(ood, 404, 16384)
model = nn.Sequential(nn.Linear(2, 48), nn.Tanh(), nn.Linear(48, 48), nn.Tanh(), nn.Linear(48, 1))
opt = torch.optim.AdamW(model.parameters(), lr=0.005, weight_decay=1e-5)
inputs, targets = tensor(train), torch.tensor(y / 20, dtype=torch.float32)
best = float("inf")
for epoch in range(1800):
    opt.zero_grad()
    loss = ((model(inputs).flatten() - targets) ** 2).mean()
    loss.backward()
    opt.step()
    if epoch % 20 == 0:
        with torch.no_grad():
            error = np.mean((model(tensor(valid)).flatten().numpy() * 20 - vy) ** 2)
            if error < best:
                best, weights = error, {k: v.detach().clone() for k, v in model.state_dict().items()}
model.load_state_dict(weights)
model.eval()
torch.save(weights, out / "asian-weights.pt")


@torch.inference_mode()
def neural(x):
    return model(tensor(x)).flatten().numpy() * 20


poly = np.linalg.lstsq(features(train), y, rcond=None)[0]
linear = LinearNDInterpolator(train, y)
results = {}
for name, fn in [("neural", neural), ("polynomial", lambda x: features(x) @ poly), ("linear", linear)]:
    pred = fn(test)
    delta = pred - ty
    assert np.isfinite(delta).all()
    results[name] = dict(rmse=float(np.sqrt(np.mean(delta ** 2))),
                         worst=float(np.max(abs(delta))),
                         bound_violations=int(((pred < 0) | (pred > test[:, 0]*100)).sum()))
    for batch in (1, 32, 192):
        times_ns = []
        for _ in range(100):
            start = time.perf_counter_ns()
            fn(test[:batch])
            times_ns.append(time.perf_counter_ns() - start)
        results[name]["median_ns_batch_" + str(batch)] = float(np.median(times_ns))
results["out_of_domain"] = dict(blocked=int((np.abs(scale(ood)) > 1).any(axis=1).sum()),
                                raw_neural_rmse=float(np.mean((neural(ood)-oy)**2)**.5))
results["mean_reference_se"] = float(se.mean())
results["train_validation_test"] = [len(train), len(valid), len(test)]
results["torch"] = str(torch.__version__)
results["seed"] = 42
(out / "asian.json").write_text(json.dumps(results, indent=2))
print(results)
