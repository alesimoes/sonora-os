# SPDX-License-Identifier: GPL-3.0-or-later
"""A sample-by-sample port of the natives' Shape-stage arithmetic, in plain Python.

Not a second implementation to ship: the reference the differentiable twin
is checked against without a C++ build (tests/test_twin_stages.py), written
as a literal transcription of the C++ loops (state machine, branching
smoother, one pole at a time), so a bug in the chunked-scan twin shows up as
a difference here. The truth for the C++ itself is `neural-render chain`
(tests/test_twin_parity.py). Mono, float64, 1x saturator.
"""
import math

from .twin_stages import (BELL_Q, COMP_KNEE_DB, GATE_ATTACK_S, GATE_FOLLOWER_S, GATE_HOLD_MS, GATE_HYST_DB,
                          SAT_DC_HZ)


def _coef(tau, rate):
    return math.exp(-1.0 / (tau * rate)) if tau > 0.0 else 0.0


def _db(x, floor):
    return max(floor, 20.0 * math.log10(x)) if x > 0.0 else floor


def gate(x, thr, range_db, release_ms, rate):
    env_r = _coef(GATE_FOLLOWER_S, rate)
    a_up, a_dn = _coef(release_ms * 1e-3, rate), _coef(GATE_ATTACK_S, rate)
    hold = GATE_HOLD_MS * 1e-3 * rate
    env, opened, hold_left, det = 0.0, False, 0.0, -range_db
    out = []
    for v in x:
        env = max(abs(v), env_r * env)
        lvl = _db(env, -400.0)
        if not opened and lvl >= thr:
            opened, hold_left = True, hold
        elif opened:
            if lvl >= thr - GATE_HYST_DB:
                hold_left = hold
            elif hold_left > 0.0:
                hold_left -= 1.0
            else:
                opened = False
        atten = 0.0 if opened else -range_db
        a = a_up if atten > det else a_dn
        det = a * det + (1.0 - a) * atten
        out.append(v * 10.0 ** (-det / 20.0))
    return out


def transient(x, attack_db, sustain_db, rate):
    fa, fr = _coef(0.0005, rate), _coef(0.020, rate)
    sa, sr = _coef(0.030, rate), _coef(0.120, rate)
    gs = _coef(0.002, rate)
    f = s = g = 0.0
    out = []
    for v in x:
        d = abs(v)
        a = fa if d > f else fr
        f = a * f + (1.0 - a) * d
        a = sa if d > s else sr
        s = a * s + (1.0 - a) * d
        f_db, s_db = _db(f, -200.0), _db(s, -200.0)
        diff = f_db - s_db
        wa = min(max((diff - 2.0) / 6.0, 0.0), 1.0)
        ws = min(max((-diff - 2.0) / 6.0, 0.0), 1.0)
        fl = min(max((f_db + 66.0) / 6.0, 0.0), 1.0)
        g = gs * g + (1.0 - gs) * fl * (attack_db * wa + sustain_db * ws)
        out.append(v * 10.0 ** (g / 20.0))
    return out


def compressor(x, thr, ratio, attack_ms, release_ms, rate):
    a_up, a_dn = _coef(attack_ms * 1e-3, rate), _coef(release_ms * 1e-3, rate)
    knee = COMP_KNEE_DB
    det = 0.0
    out = []
    for v in x:
        xd = _db(abs(v), -400.0)
        over = xd - thr
        if 2.0 * over < -knee:
            y = xd
        elif 2.0 * abs(over) <= knee:
            t = over + 0.5 * knee
            y = xd + (1.0 / ratio - 1.0) * t * t / (2.0 * knee)
        else:
            y = thr + over / ratio
        cdb = xd - y
        a = a_up if cdb > det else a_dn
        det = a * det + (1.0 - a) * cdb
        out.append(v * 10.0 ** (-det / 20.0))
    return out


def saturator(x, drive_db, rate):
    g = 10.0 ** (drive_db / 20.0)
    r = math.exp(-2.0 * math.pi * SAT_DC_HZ / rate)
    x1 = y1 = 0.0
    out = []
    for v in x:
        w = math.tanh(v * g) / g
        y1 = w - x1 + r * y1
        x1 = w
        out.append(y1)
    return out


def biquad(x, b, a):
    """Direct form I with b = (b0, b1, b2), a = (a1, a2)."""
    x1 = x2 = y1 = y2 = 0.0
    out = []
    for v in x:
        y = b[0] * v + b[1] * x1 + b[2] * x2 - a[0] * y1 - a[1] * y2
        x2, x1, y2, y1 = x1, v, y1, y
        out.append(y)
    return out


def bell_coeffs(freq_hz, gain_db, rate, q=BELL_Q):
    """Vicanek's matched peaking section, transcribed from common/dsp/src/biquad.cpp (boost; a cut is inverted)."""
    g_abs = abs(gain_db)
    a = 10.0 ** (g_abs / 40.0)
    w0 = 2.0 * math.pi * freq_hz / rate
    zeta = 1.0 / (2.0 * a * q)
    r = math.exp(-zeta * w0)
    a1 = -2.0 * r * math.cos(w0 * math.sqrt(1.0 - zeta * zeta))
    a2 = math.exp(-2.0 * zeta * w0)
    A0, A1, A2 = (1 + a1 + a2) ** 2, (1 - a1 + a2) ** 2, -4.0 * a2
    p1 = math.sin(0.5 * w0) ** 2
    p0 = 1.0 - p1
    p2 = 4.0 * p0 * p1
    g2 = a ** 4                                     # |H(w0)|^2 = 10^(gain/10), as design_matched passes it
    R1 = (A0 * p0 + A1 * p1 + A2 * p2) * g2
    R2 = (-A0 + A1 + 4.0 * (p0 - p1) * A2) * g2
    B2 = (R1 - R2 * p1 - A0) / (4.0 * p1 * p1)
    B1 = R2 + A0 + 4.0 * (p1 - p0) * B2
    sq0, sq1 = math.sqrt(max(A0, 0.0)), math.sqrt(max(B1, 0.0))
    w = 0.5 * (sq0 + sq1)
    b0 = 0.5 * (w + math.sqrt(max(w * w + B2, 0.0)))
    b1 = 0.5 * (sq0 - sq1)
    b2 = -B2 / (4.0 * b0)
    if gain_db < 0.0:
        return (1.0 / b0, a1 / b0, a2 / b0), (b1 / b0, b2 / b0)
    return (b0, b1, b2), (a1, a2)
