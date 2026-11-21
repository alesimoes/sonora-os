# SPDX-License-Identifier: GPL-3.0-or-later
"""Differentiable one-pole recursions for the drum Shape twin.

The natives' detectors are first-order recursions
y[t] = a[t] y[t-1] + (1 - a[t]) x[t] (common/dsp/dynamics.h BranchingSmoother,
time_constant_coeff). A Python loop over 19 200 samples per hit with autograd
on every step would cost seconds per iteration, so the recursion is solved in
chunks: inside a chunk y[j] = P[j] (carry + cumsum(b / P)) with P the running
product of a, then the chunk carries are chained in a short loop. The branch
(attack or release coefficient) is decided by the plain sequential pass on
detached values, as the C++ does, and carries no gradient: the gradient flows
through the coefficients and the signal, exact for the chosen branch.
"""
import numpy as np
import torch

CHUNK = 32
A_MIN = 1e-4  # P over CHUNK samples stays above 1e-128, far from float64 underflow


def coeff(tau_s, rate):
    """dsp::time_constant_coeff, differentiable in tau_s (a tensor)."""
    return torch.exp(-1.0 / (tau_s.clamp_min(1e-9) * rate))


def time_coeff_float(tau_s, rate):
    return float(np.exp(-1.0 / (tau_s * rate))) if tau_s > 0.0 else 0.0


def lin_scan(a, b, y0):
    """y[t] = a[t] y[t-1] + b[t]; a, b: [B, T]; y0: [B]. Solved in float64."""
    dtype = a.dtype
    a = a.to(torch.float64).clamp_min(A_MIN)
    b = b.to(torch.float64)
    y0 = y0.to(torch.float64)
    bsz, n = a.shape
    pad = (-n) % CHUNK
    if pad:
        a = torch.cat([a, torch.ones(bsz, pad, dtype=a.dtype)], 1)
        b = torch.cat([b, torch.zeros(bsz, pad, dtype=b.dtype)], 1)
    nc = a.shape[1] // CHUNK
    ac = a.reshape(bsz, nc, CHUNK)
    bc = b.reshape(bsz, nc, CHUNK)
    prod = torch.cumprod(ac, dim=2)
    local = prod * torch.cumsum(bc / prod, dim=2)
    carry = y0
    starts = []
    for k in range(nc):
        starts.append(carry)
        carry = local[:, k, -1] + prod[:, k, -1] * carry
    start = torch.stack(starts, dim=1)  # [B, nc]: the value entering each chunk
    y = local + prod * start.unsqueeze(2)
    return y.reshape(bsz, nc * CHUNK)[:, :n].to(dtype)


def branch_mask(x, y0, a_up, a_dn):
    """Which samples take the attack coefficient: x[t] > y[t-1], run sequentially.

    x: [B, T] numpy float64, y0: [B], a_up and a_dn: floats.
    """
    # Plain floats per row: for the batch sizes of a fit (a few hits) this is several times faster than
    # numpy calls on [B]-sized arrays at every one of ~19 000 steps.
    bsz, n = x.shape
    mask = np.zeros((bsz, n), dtype=bool)
    for r in range(bsz):
        y = float(y0[r])
        row = x[r].tolist()
        m = [False] * n
        for t, xt in enumerate(row):
            if xt > y:
                m[t] = True
                y = a_up * y + (1.0 - a_up) * xt
            else:
                y = a_dn * y + (1.0 - a_dn) * xt
        mask[r] = m
    return mask


def branching_smooth(x, tau_up_s, tau_dn_s, rate, y0=None):
    """BranchingSmoother: tau_up_s when the input is above the state, tau_dn_s otherwise.

    x: [B, T]; tau_*: 0-d tensors (they may require grad); y0: [B] or zeros.
    """
    a_up = coeff(tau_up_s, rate)
    a_dn = coeff(tau_dn_s, rate)
    if y0 is None:
        y0 = torch.zeros(x.shape[0], dtype=x.dtype)
    with torch.no_grad():
        m = branch_mask(x.detach().double().numpy(), y0.detach().double().numpy(),
                        float(a_up), float(a_dn))
    mask = torch.from_numpy(m)
    a = torch.where(mask, a_up.to(x.dtype), a_dn.to(x.dtype))
    return lin_scan(a, (1.0 - a) * x, y0)


def one_pole(x, a, y0=None):
    """y[t] = a y[t-1] + (1 - a) x[t] with a fixed (float) or learnable (0-d tensor) pole."""
    if y0 is None:
        y0 = torch.zeros(x.shape[0], dtype=x.dtype)
    a_t = a.to(x.dtype).expand_as(x) if torch.is_tensor(a) else torch.full_like(x, float(a))
    return lin_scan(a_t, (1.0 - a_t) * x, y0)


def dc_block(x, r):
    """y[n] = x[n] - x[n-1] + r y[n-1] (the saturator's DC blocker)."""
    xm1 = torch.cat([torch.zeros_like(x[:, :1]), x[:, :-1]], 1)
    return lin_scan(torch.full_like(x, float(r)), x - xm1, torch.zeros(x.shape[0], dtype=x.dtype))
