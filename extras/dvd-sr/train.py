# SPDX-License-Identifier: LGPL-2.1-or-later
"""Train a small luminance residual network on generated edges, textures, grain and blocks.

Run with NumPy 2.2.6, OPENBLAS_NUM_THREADS=1. No video files are read.
The four outputs represent TL, TR, BL, BR relative to linear interpolation.
"""
from pathlib import Path
import numpy as np

rng = np.random.default_rng(1313)


def patches(n):
    y, x = np.mgrid[-4.5:5, -4.5:5] / 2
    angle, offset, width, contrast, stripe = rng.random((5, n, 1, 1))
    angle *= np.pi
    d = x * np.cos(angle) + y * np.sin(angle) + 4 * offset - 2
    d = np.where(stripe > .7, abs(d) - .45, d)
    edge = np.tanh(d / (.13 + width * .65))
    plane = (x * rng.normal(size=(n, 1, 1)) + y * rng.normal(size=(n, 1, 1))) * .025
    texture = np.sin(d * rng.uniform(.4, 2.5, (n, 1, 1))) * rng.uniform(0, .085, (n, 1, 1))
    detail = np.where(stripe < .2, 0, (.8 * contrast - .4) * edge + texture)
    sharp = np.clip(.5 + detail + plane, .06, .92)
    low = sharp.reshape(n, 5, 2, 5, 2).mean((2, 4))
    # Simulate lost high frequencies, quantization and block DC errors.
    blur = rng.uniform(0, .38, (n, 1, 1))
    padded = np.pad(low, ((0, 0), (1, 1), (1, 1)), mode='edge')
    adjacent = (padded[:, :-2, 1:-1] + padded[:, 2:, 1:-1] +
                padded[:, 1:-1, :-2] + padded[:, 1:-1, 2:]) / 4
    low += blur * (adjacent - low)
    low += rng.normal(size=low.shape) * rng.uniform(.004, .04, (n, 1, 1))
    for axis in (1, 2):
        pos = np.arange(5).reshape((1, 5, 1) if axis == 1 else (1, 1, 5))
        low += (pos >= rng.integers(1, 9, (n, 1, 1))) * rng.normal(0, .022, (n, 1, 1))
    quant = rng.uniform(.004, .035, (n, 1, 1))
    low = np.round(low / quant) * quant
    center = low[:, 2, 2:3]
    a = low[:, [1, 1, 3, 3], [1, 3, 1, 3]]
    b = low[:, [1, 1, 3, 3], 2]
    c = low[:, 2, [1, 3, 1, 3]]
    base = (9 * center + 3 * (b + c) + a) / 16
    target = sharp[:, 4:6, 4:6].reshape(n, 4)
    return low.reshape(n, 25) - center, target - base


def predict(x, params):
    w, bias, out = params
    features = np.maximum(x @ w + bias, 0)
    return features, features @ out


def train():
    params = [rng.normal(size=(25, 32)) * .3, np.full(32, .02),
              rng.normal(size=(32, 4)) * .08]
    first = [np.zeros_like(p) for p in params]
    second = [np.zeros_like(p) for p in params]
    x, y = (np.concatenate(v) for v in zip(*(patches(8192) for _ in range(16))))
    for step in range(1, 10001):
        idx = rng.integers(len(x), size=512)
        features, pred = predict(x[idx], params)
        err = pred - y[idx]
        grad = (err @ params[2].T) * (features > 0)
        for i, g in enumerate([x[idx].T @ grad, grad.sum(0), features.T @ err]):
            first[i] = .9 * first[i] + .1 * g
            second[i] = .999 * second[i] + .001 * g**2
            params[i] -= (.002 if step > 7500 else .004) * first[i] / (np.sqrt(second[i]) + 1e-8)
    return params


if __name__ == '__main__':
    w, bias, out = train()
    x, y = patches(8192)
    correction = predict(x, [w, bias, out])[1] - np.maximum(bias, 0) @ out
    correction = np.clip(correction, -.12, .12)
    baseline, model = [np.mean(a**2) for a in (y, y - correction)]
    print('Held-out synthetic patch MSE, linear and learned (before renderer filtering)', baseline, model)
    assert np.isfinite(model) and model < .85 * baseline
    # Historical synthetic baseline only. Production uses LiveActionSR.
