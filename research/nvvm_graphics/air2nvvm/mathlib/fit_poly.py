#!/usr/bin/env python3
"""Near-minimax polynomial coefficients for metal_math.c (Lawson-weighted least squares on Chebyshev nodes, with
mpmath references), rounded to float, and the relative error of the float-rounded polynomial evaluated in double.
usage: fit_poly.py            prints every fit as C initializers
"""
import mpmath as mp
import numpy as np

mp.mp.dps = 40


def fit(name, g, lo, hi, deg, var=lambda x: x, n=4000, iters=60):
    """g(x) ~ sum c_k var(x)^k; returns float32 coefficients (lowest first)"""
    k = np.arange(n)
    xs = [mp.mpf(lo) + (mp.mpf(hi) - mp.mpf(lo)) * (1 - mp.cos(mp.pi * (i + 0.5) / n)) / 2 for i in k]
    ys = np.array([float(g(x)) for x in xs])
    vs = np.array([float(var(x)) for x in xs])
    A = np.vander(vs, deg + 1, increasing=True)
    w = np.ones(n)
    scale = np.maximum(np.abs(ys), 1e-300)
    for _ in range(iters):
        W = np.sqrt(w) / scale
        c, *_ = np.linalg.lstsq(A * W[:, None], ys * W, rcond=None)
        err = np.abs(A @ c - ys) / scale
        w = w * (err + 1e-30)
        w /= w.sum()
    cf = np.float32(c)
    err32 = np.abs(A @ cf.astype(np.float64) - ys) / scale
    print(f'/* {name}: degree {deg} on [{lo:.6g},{hi:.6g}], max rel err (float coefs) {err32.max():.3g} = 2^{np.log2(err32.max()):.1f} */')
    print(f'static const float {name}[{deg + 1}] = {{' + ', '.join(f'{float(x):.9e}f' for x in cf) + '};')
    return cf


ln2 = mp.log(2)
# exp: (e^r - 1 - r) / r^2 on [-ln2/2, ln2/2]
fit('EXP_P', lambda r: (mp.exp(r) - 1 - r) / r**2 if r != 0 else mp.mpf(0.5), -0.3466, 0.3466, 5)
# exp2: (2^f - 1) / f on [-0.5, 0.5]
fit('EXP2_P', lambda f: (mp.power(2, f) - 1) / f if f != 0 else ln2, -0.5, 0.5, 6)
# exp10: (10^r - 1) / r on [-log10(2)/2, log10(2)/2]
fit('EXP10_P', lambda r: (mp.power(10, r) - 1) / r if r != 0 else mp.log(10), -0.1506, 0.1506, 6)
# log1p: (log1p(f) - f + f^2/2) / f^3 on [sqrt(1/2)-1, sqrt(2)-1]
fit('LOG_P', lambda f: (mp.log1p(f) - f + f**2 / 2) / f**3 if f != 0 else mp.mpf(1) / 3, -0.29290, 0.41422, 8)
# sin: (sin r - r) / r^3 in r^2 on [0, pi/4]
fit('SIN_P', lambda r: (mp.sin(r) - r) / r**3 if r != 0 else -mp.mpf(1) / 6, 1e-4, mp.pi / 4, 3, var=lambda r: r * r)
# cos: (cos r - 1 + r^2/2) / r^4 in r^2
fit('COS_P', lambda r: (mp.cos(r) - 1 + r**2 / 2) / r**4 if r != 0 else mp.mpf(1) / 24, 1e-4, mp.pi / 4, 3, var=lambda r: r * r)
# tan: (tan r - r) / r^3 in r^2 on [0, pi/4]
fit('TAN_P', lambda r: (mp.tan(r) - r) / r**3 if r != 0 else mp.mpf(1) / 3, 1e-4, mp.pi / 4, 6, var=lambda r: r * r)
# atan: (atan z - z) / z^3 in z^2 on [0, tan(pi/8)]
fit('ATAN_P', lambda z: (mp.atan(z) - z) / z**3 if z != 0 else -mp.mpf(1) / 3, 1e-4, mp.tan(mp.pi / 8), 5, var=lambda z: z * z)
# asin: (asin x - x) / x^3 in x^2 on [0, 0.5]
fit('ASIN_P', lambda x: (mp.asin(x) - x) / x**3 if x != 0 else mp.mpf(1) / 6, 1e-4, 0.5, 5, var=lambda x: x * x)
# sinh: (sinh x - x) / x^3 in x^2 on [0, 1]
fit('SINH_P', lambda x: (mp.sinh(x) - x) / x**3 if x != 0 else mp.mpf(1) / 6, 1e-4, 1, 4, var=lambda x: x * x)
# tanh: (tanh x - x) / x^3 in x^2 on [0, 0.55]
fit('TANH_P', lambda x: (mp.tanh(x) - x) / x**3 if x != 0 else -mp.mpf(1) / 3, 1e-4, 0.55, 6, var=lambda x: x * x)
