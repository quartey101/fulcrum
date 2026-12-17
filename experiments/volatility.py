"""Synthetic smile interpolation in total variance. Reject extrapolation."""
import csv
from pathlib import Path

import numpy as np
from scipy.interpolate import RegularGridInterpolator
from scipy.optimize import brentq
from scipy.special import ndtr

out = Path('out/evidence')
out.mkdir(exist_ok=True, parents=True)


def price(s, k, t, sigma):
    width = sigma*np.sqrt(t)
    d = (np.log(s/k) + .03*t)/width + width/2
    return s*ndtr(d)-k*np.exp(-.03*t)*ndtr(d-width)


strikes = np.arange(80, 121, 5)
days = [30, 90, 180, 365]
variances = []
for d in days:
    t = d/365
    smile = []
    for k in strikes:
        x = np.log(k/100)
        vol = .21 - .16*x + .32*x*x + .02*t
        premium = price(100,k,t,vol)
        iv = brentq(lambda v: price(100,k,t,v) - premium, 1e-5, 3)
        assert abs(price(100,k,t,iv) - premium) < 1e-9
        smile.append(t * iv**2)
    variances.append(smile)
assert np.min(np.diff(variances, axis=0)) >= 0
surface = RegularGridInterpolator((days,strikes),variances,bounds_error=True)
with (out/'surface.csv').open('w', newline='') as f:
    writer = csv.writer(f)
    writer.writerow(['days','strike','volatility','call','source'])
    for d in (30,60,90,120,180,270,365):
        for k in np.arange(80,121,2.5):
            vol = np.sqrt(surface((d,k)) * 365 / d)
            writer.writerow([d,k,float(vol),float(price(100,k,d/365,vol)),
                             'synthetic' if d in days and k in strikes else 'interpolated'])
