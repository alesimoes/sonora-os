# SPDX-License-Identifier: GPL-3.0-or-later
"""The analog models and the bounded search behind tools/rack-finish-solve
(plan finisher.role_rack 11h, section 5.6). Pure functions, no engine, no
clock, no random: the same input gives the same plan.

A model returns the magnitude in dB of the stage at a frequency; the solver
fits parameters so that the model's CHANGE from the current parameters equals
the measured per-band error. `sonora-analyze compare A B` gain_db is A - B, so
NEGATIVE means the rack (B) is stronger and the change to ask is gain_db.
"""
import cmath
import math

SLOPE_ORDER = (2, 4, 8)  # hicut_slope 0/1/2 = 12/24/48 dB/oct


class Spec:
    """One parameter: range, log or linear axis, and its default."""

    def __init__(self, lo, hi, default, log=False, choice=False):
        self.lo, self.hi, self.default, self.log, self.choice = lo, hi, default, log, choice

    def clamp(self, v):
        return min(self.hi, max(self.lo, v))

    def to_axis(self, v):
        return math.log(v) if self.log else v

    def from_axis(self, x):
        return self.clamp(math.exp(x) if self.log else x)

    def step0(self):
        return (math.log(self.hi / self.lo) if self.log else self.hi - self.lo) / 8.0


MASTER_SPECS = {
    "air": Spec(-12.0, 6.0, 0.0), "air_hz": Spec(4000.0, 16000.0, 12000.0, log=True),
    "hicut_hz": Spec(4000.0, 22000.0, 22000.0, log=True), "hicut_slope": Spec(0, 2, 1, choice=True),
}
for _n, _hz in ((1, 125.0), (2, 500.0), (3, 1000.0), (4, 4000.0)):
    MASTER_SPECS["note%d_hz" % _n] = Spec(40.0, 16000.0, _hz, log=True)
    MASTER_SPECS["note%d_db" % _n] = Spec(-12.0, 9.0, 0.0)
    MASTER_SPECS["note%d_q" % _n] = Spec(0.5, 12.0, 2.0, log=True)
TRACK_SPECS = {
    "hicut_hz": Spec(4000.0, 22000.0, 22000.0, log=True), "hicut_slope": Spec(0, 2, 2, choice=True),
    "mono_hz": Spec(20.0, 250.0, 20.0, log=True), "width_hz": Spec(100.0, 2000.0, 400.0, log=True),
    "width_low": Spec(0.0, 300.0, 100.0), "width_high": Spec(0.0, 300.0, 100.0),
}
MONO_OFF_HZ = 20.0


def _db(z):
    return 20.0 * math.log10(max(abs(z), 1e-9))


def high_shelf_db(f, gain_db, fc, q=0.7071):
    if abs(gain_db) < 1e-9:
        return 0.0
    a = 10 ** (gain_db / 40.0)
    s = 1j * f / fc
    k = math.sqrt(a) / q
    return _db(a * (a * s * s + k * s + 1) / (s * s + k * s + a))


def bell_db(f, gain_db, fc, q):
    if abs(gain_db) < 1e-9:
        return 0.0
    a = 10 ** (gain_db / 40.0)
    s = 1j * f / fc
    return _db((s * s + s * a / q + 1) / (s * s + s / (a * q) + 1))


def hicut_db(f, fc, slope):
    if fc >= 21999.0:
        return 0.0
    n = SLOPE_ORDER[int(round(min(2, max(0, slope))))]
    return -10.0 * math.log10(1.0 + (f / fc) ** (2 * n))


def master_db(f, p):
    """Air shelf + high cut + the four notes, in dB at f."""
    t = high_shelf_db(f, p["air"], p["air_hz"]) + hicut_db(f, p["hicut_hz"], p["hicut_slope"])
    for n in (1, 2, 3, 4):
        t += bell_db(f, p["note%d_db" % n], p["note%d_hz" % n], p["note%d_q" % n])
    return t


def side_gain_db(f, p):
    """Side-only gain of the Track width stage at f: mono below mono_hz, width_low
    up to width_hz, width_high above (LR8 splits)."""
    def hp(fc):  # Linkwitz-Riley 48 dB/oct: low + high sum to 1 in amplitude
        r = (f / fc) ** 8
        return r / (1 + r)
    mono = 1.0 if p["mono_hz"] <= MONO_OFF_HZ + 1e-9 else hp(p["mono_hz"])
    h = hp(p["width_hz"])
    amp = mono * (p["width_low"] / 100.0 * (1 - h) + p["width_high"] / 100.0 * h)
    return _db(amp)


def corr_of(side_mid_db):
    r = 10 ** (side_mid_db / 10.0)
    return (1 - r) / (1 + r)


def cost_of(error_of, params):
    return sum(e * e for e in error_of(params))


def coordinate_search(error_of, start, specs, free, max_iter=60, tol=1e-4):
    """Deterministic bounded coordinate descent on sum(error_of(p)^2). Each free
    parameter is tried up and down by a step that halves when a whole sweep
    brings nothing; choices are tried at every value. Never leaves the ranges,
    never returns a worse cost than `start`. Returns (params, cost, iterations)."""
    best = {k: specs[k].clamp(v) for k, v in start.items()}
    best_cost = cost_of(error_of, best)
    steps = {k: specs[k].step0() for k in free if not specs[k].choice}
    it = 0
    while it < max_iter and (any(x > 1e-3 for x in steps.values()) or (it == 0 and free)):
        it += 1
        improved = False
        for k in free:
            sp = specs[k]
            trials = [float(v) for v in range(int(sp.lo), int(sp.hi) + 1)] if sp.choice else [
                sp.from_axis(sp.to_axis(best[k]) + d * steps[k]) for d in (-1, 1)]
            for v in trials:
                cand = dict(best)
                cand[k] = v
                c = cost_of(error_of, cand)
                if c < best_cost - tol:
                    best, best_cost, improved = cand, c, True
        if not improved:
            steps = {k: s / 2 for k, s in steps.items()}
    return best, best_cost, it
