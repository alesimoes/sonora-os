# SPDX-License-Identifier: GPL-3.0-or-later
"""Differentiable twins of the five natives the drum Shape stage chains.

Each function mirrors one processor of plugins/native at the settings the
Shape stage uses (mono, key filters off, the defaults of the parameters the
Shape stage does not fit) and is written from that source, not from any
third party:

  gate       plugins/native/gate/src/gate.cpp        (gate mode, hold, hysteresis)
  transient  plugins/native/transient/src/transient.cpp
  compressor plugins/native/compressor/src/compressor.cpp (peak detector, knee 6 dB)
  eq         plugins/native/eq/src/eq.cpp bells, common/dsp/src/biquad.cpp
             (Vicanek, "Matched Second Order Digital Filters", 2016)
  saturator  plugins/native/saturator/src/saturator.cpp (soft curve, 1x)

Everything is float64 [B, T] (B hits, T samples). Known differences from the
C++, said here and held by the parity measurement against `neural-render
chain` (training/tests/test_twin_parity.py): the saturator runs at 1x, the
C++ at 4x (its aliasing and halfband are not twinned); the gate's open or
closed decision is a hard sequential pass (no gradient to its threshold, hold
or hysteresis; the fitter searches the threshold instead).
"""
import math

import numpy as np
import torch

from . import scan

GATE_ATTACK_S = 0.5e-3     # gate.cpp kParams default attack 0.5 ms
GATE_HOLD_MS = 20.0        # default hold
GATE_HYST_DB = 4.0         # default hysteresis
GATE_FOLLOWER_S = 0.010    # kFollowerFall
COMP_KNEE_DB = 6.0         # default knee
BELL_Q = 1.0               # default bell Q
SAT_DC_HZ = 5.0            # saturator.h kDcHz


def _db_to_gain(db):
    return torch.pow(10.0, db / 20.0)


def _lvl_db(x, floor=1e-20):
    return 20.0 * torch.log10(x.clamp_min(floor))


# ---- gate ------------------------------------------------------------------

def gate_open_mask(x, thr_db, hold_ms, hyst_db, rate):
    """The sequential open/closed decision of gate.cpp for B hits; True = open. No gradient."""
    ax = np.abs(x.detach().double().numpy())
    bsz, n = ax.shape
    r = math.exp(-1.0 / (GATE_FOLLOWER_S * rate))
    hold = hold_ms * 1e-3 * rate
    out = np.zeros((bsz, n), dtype=bool)
    # The thresholds in the linear domain: lvl >= thr  <=>  env >= 10^(thr/20), no log per sample.
    open_at, keep_at = 10.0 ** (thr_db / 20.0), 10.0 ** ((thr_db - hyst_db) / 20.0)
    for b in range(bsz):
        env, opened, hold_left = 0.0, False, 0.0
        m = [False] * n
        for t, v in enumerate(ax[b].tolist()):
            rv = r * env
            env = v if v > rv else rv
            if not opened:
                if env >= open_at:
                    opened, hold_left = True, hold
            elif env >= keep_at:
                hold_left = hold
            elif hold_left > 0.0:
                hold_left -= 1.0
            else:
                opened = False
            m[t] = opened
        out[b] = m
    return out


def gate(x, thr_db, range_db, release_ms, rate, mask=None):
    """Gate mode. range_db <= 0 is the closed gain; release_ms the time the gate closes in."""
    if mask is None:
        mask = gate_open_mask(x, thr_db, GATE_HOLD_MS, GATE_HYST_DB, rate)
    closed = torch.from_numpy(~mask).to(x.dtype)
    full = -range_db  # attenuation in dB when closed, >= 0
    atten = closed * full
    # det_.set_times(release, attack): a rising attenuation (closing) takes the release time.
    a = scan.branching_smooth(atten, release_ms * 1e-3, torch.tensor(GATE_ATTACK_S, dtype=x.dtype), rate,
                              y0=full.expand(x.shape[0]).to(x.dtype))
    return x * _db_to_gain(-a)


# ---- transient -------------------------------------------------------------

_FAST = (0.0005, 0.020)
_SLOW = (0.030, 0.120)
_GAIN_SMOOTH_S = 0.002
_DEAD_DB, _FULL_DB, _FLOOR_DB, _FLOOR_FADE_DB = 2.0, 6.0, -66.0, 6.0


def transient(x, attack_db, sustain_db, rate):
    det = x.abs()
    t = lambda v: torch.tensor(v, dtype=x.dtype)
    f = scan.branching_smooth(det, t(_FAST[0]), t(_FAST[1]), rate)
    s = scan.branching_smooth(det, t(_SLOW[0]), t(_SLOW[1]), rate)
    f_db = _lvl_db(f, 1e-10)
    diff = f_db - _lvl_db(s, 1e-10)
    wa = ((diff - _DEAD_DB) / _FULL_DB).clamp(0.0, 1.0)
    ws = ((-diff - _DEAD_DB) / _FULL_DB).clamp(0.0, 1.0)
    fl = ((f_db - _FLOOR_DB) / _FLOOR_FADE_DB).clamp(0.0, 1.0)
    target = fl * (attack_db * wa + sustain_db * ws)
    g = scan.one_pole(target, scan.time_coeff_float(_GAIN_SMOOTH_S, rate))
    return x * _db_to_gain(g)


# ---- compressor ------------------------------------------------------------

def _compressor_reduction_db(x_db, thr, ratio, knee):
    """x - compressor_curve_db(x): the dB the curve takes off."""
    over = x_db - thr
    slope = 1.0 - 1.0 / ratio
    in_knee = (2.0 * over.abs() <= knee) & (knee > 0.0)
    t = over + 0.5 * knee
    soft = slope * t * t / (2.0 * knee)
    hard = slope * over
    zero = torch.zeros_like(x_db)
    return torch.where(2.0 * over < -knee, zero, torch.where(in_knee, soft, hard))


def compressor(x, thr_db, ratio, attack_ms, release_ms, rate):
    lvl = _lvl_db(x.abs(), 1e-20)
    cdb = _compressor_reduction_db(lvl, thr_db, ratio, COMP_KNEE_DB)
    red = scan.branching_smooth(cdb, attack_ms * 1e-3, release_ms * 1e-3, rate)
    return x * _db_to_gain(-red)


# ---- saturator -------------------------------------------------------------

def saturator(x, drive_db, rate):
    g = _db_to_gain(drive_db)
    wet = torch.tanh(x * g) / g
    return scan.dc_block(wet, math.exp(-2.0 * math.pi * SAT_DC_HZ / rate))


# ---- eq (matched bells) ----------------------------------------------------

def bell_response(freq_hz, gain_db, rate, n_bins, q=BELL_Q):
    """Complex response of one matched peaking section at the rfft bins of an N = 2 (n_bins - 1) FFT.

    Boost: eqs. (43)-(45) of Vicanek 2016 as common/dsp biquad.cpp peak_boost();
    a cut is the exact reciprocal of the boost of the same size (design_matched flips it).
    """
    g_abs = torch.sqrt(gain_db * gain_db + 1e-12)
    a = torch.pow(10.0, g_abs / 40.0)
    w0 = 2.0 * math.pi * freq_hz / rate
    zeta = 1.0 / (2.0 * a * q)                      # d1 / (2 d2 wn), wn = 1
    r = torch.exp(-zeta * w0)
    a1 = -2.0 * r * torch.cos(w0 * torch.sqrt((1.0 - zeta * zeta).clamp_min(1e-12)))
    a2 = torch.exp(-2.0 * zeta * w0)
    A0 = (1.0 + a1 + a2) ** 2
    A1 = (1.0 - a1 + a2) ** 2
    A2 = -4.0 * a2
    p1 = torch.sin(0.5 * w0) ** 2
    p0 = 1.0 - p1
    p2 = 4.0 * p0 * p1
    g2 = a ** 4                                     # |H(w0)|^2 = 10^(gain/10), as design_matched passes it
    R1 = (A0 * p0 + A1 * p1 + A2 * p2) * g2
    R2 = (-A0 + A1 + 4.0 * (p0 - p1) * A2) * g2
    B0 = A0
    B2 = (R1 - R2 * p1 - B0) / (4.0 * p1 * p1)
    B1 = R2 + B0 + 4.0 * (p1 - p0) * B2
    sq0 = torch.sqrt(B0.clamp_min(0.0))
    sq1 = torch.sqrt(B1.clamp_min(1e-30))
    w = 0.5 * (sq0 + sq1)
    b0 = 0.5 * (w + torch.sqrt((w * w + B2).clamp_min(1e-30)))
    b1 = 0.5 * (sq0 - sq1)
    b2 = -B2 / (4.0 * b0)
    om = torch.linspace(0.0, math.pi, n_bins, dtype=torch.float64)
    z1 = torch.exp(-1j * om)
    z2 = z1 * z1
    h = (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2)
    return torch.where(gain_db < 0.0, 1.0 / h, h)


def eq(x, freqs_hz, gains_db, rate):
    """Four (or fewer) bells by frequency sampling on a padded FFT; the tail past T is cut."""
    n = x.shape[1]
    nfft = 1 << (n + 4096 - 1).bit_length()
    h = torch.ones(nfft // 2 + 1, dtype=torch.complex128)
    for f, g in zip(freqs_hz, gains_db):
        h = h * bell_response(f, g, rate, nfft // 2 + 1)
    spec = torch.fft.rfft(x, n=nfft)
    return torch.fft.irfft(spec * h, n=nfft)[:, :n]
