# SPDX-License-Identifier: GPL-3.0-or-later
"""A seeded synthetic kick and snare generator: arithmetic, no recording, no sample.

The known truth of plan §7: a voice (what the drum is) and a chain (what we do
to it) are both known numbers, so a fit can be scored against them. Kick: a
body sine sweeping down with an exponential decay, a beater click (band-limited
noise burst) and a sub partial. Snare: a body mode, inharmonic ring partials,
a band-limited noise "wires" burst and a stick click. Velocity changes level
and, as on a real drum, brightness (click and wires grow faster than the body).
Hits are laid in windows of the class length with the onset at PRE_MS, the
layout every other module of the package reads.
"""
import numpy as np

from .common import RATE, hit_samples, pre_samples

KICK_VOICE = {"f_start": 170.0, "f_end": 55.0, "sweep_ms": 18.0, "decay_ms": 160.0, "click_db": -14.0,
              "click_lo": 2500.0, "click_hi": 6500.0, "sub_hz": 46.0, "sub_db": -12.0, "sub_decay_ms": 220.0}
SNARE_VOICE = {"f0": 195.0, "body_decay_ms": 90.0, "ring_db": -14.0, "ring_decay_ms": 170.0,
               "wires_db": -8.0, "wires_lo": 2200.0, "wires_hi": 9500.0, "wires_decay_ms": 150.0,
               "click_db": -16.0}


def default_voice(cls):
    return dict(KICK_VOICE if cls == "kick" else SNARE_VOICE)


def varied_voice(cls, rng, spread=0.15):
    """Another drum of the same class: every number moved by up to `spread` (relative)."""
    v = default_voice(cls)
    for k, x in v.items():
        v[k] = x * (1.0 + spread * (2.0 * rng.random() - 1.0)) if x > 0 else x * (1.0 - spread * rng.random())
    return v


def _band_noise(rng, n, lo, hi, rate):
    spec = np.fft.rfft(rng.standard_normal(n))
    f = np.fft.rfftfreq(n, 1.0 / rate)
    edge = 0.15
    win = np.clip((f - lo) / (edge * lo), 0, 1) * np.clip((hi - f) / (edge * hi), 0, 1)
    out = np.fft.irfft(spec * win, n=n)
    return out / (np.sqrt(np.mean(out ** 2)) + 1e-12)


def _env(t, decay_ms, attack_ms=0.4):
    tau = decay_ms * 1e-3 / 6.9  # T60
    return np.exp(-t / tau) * np.clip(t / (attack_ms * 1e-3), 0.0, 1.0)


def _amp(db):
    return 10.0 ** (db / 20.0)


def _kick(v, vel, rng, n, rate):
    t = np.arange(n) / rate
    f = v["f_end"] + (v["f_start"] * (0.8 + 0.2 * vel) - v["f_end"]) * np.exp(-t / (v["sweep_ms"] * 1e-3))
    body = np.sin(2.0 * np.pi * np.cumsum(f) / rate) * _env(t, v["decay_ms"])
    sub = np.sin(2.0 * np.pi * v["sub_hz"] * t) * _env(t, v["sub_decay_ms"], 3.0) * _amp(v["sub_db"])
    click = _band_noise(rng, n, v["click_lo"], v["click_hi"], rate) * _env(t, 6.0, 0.1) * _amp(v["click_db"]) * vel
    return 0.9 * vel * (body + sub) + 0.9 * click


def _snare(v, vel, rng, n, rate):
    t = np.arange(n) / rate
    f0 = v["f0"]
    body = np.sin(2.0 * np.pi * f0 * t - 2.0 * np.exp(-t / 0.01)) * _env(t, v["body_decay_ms"])
    ring = sum(np.sin(2.0 * np.pi * f0 * r * t + 1.3 * i) * _amp(-3.0 * i)
               for i, r in enumerate((1.59, 2.14, 2.65))) * _env(t, v["ring_decay_ms"], 1.0) * _amp(v["ring_db"])
    wires = (_band_noise(rng, n, v["wires_lo"], v["wires_hi"], rate) * _env(t, v["wires_decay_ms"], 1.0)
             * _amp(v["wires_db"]) * vel ** 1.5)
    click = _band_noise(rng, n, 3000.0, 8000.0, rate) * _env(t, 3.0, 0.1) * _amp(v["click_db"]) * vel
    return 0.8 * vel * (body + ring) + 0.8 * (wires + click)


def render_hits(cls, voice, count, seed, vel_range=(0.35, 1.0), rate=RATE):
    """[count, L] hits, onset at pre_samples(); the noise and the velocity differ per hit."""
    rng = np.random.default_rng(seed)
    length, pre = hit_samples(cls, rate), pre_samples(rate)
    hits = np.zeros((count, length))
    make = _kick if cls == "kick" else _snare
    for i in range(count):
        vel = vel_range[0] + (vel_range[1] - vel_range[0]) * rng.random()
        body = make(voice, vel, rng, length - pre, rate)
        fade = int(0.02 * rate)
        body[-fade:] *= np.linspace(1.0, 0.0, fade)
        hits[i, pre:] = body
    return hits


def to_track(hits, gap_s=0.25, rate=RATE):
    """The hits in a row with silence between, plus the onset times (s): what a trainer reads as a track."""
    gap = int(gap_s * rate)
    pre = pre_samples(rate)
    out, onsets, pos = [], [], 0
    for h in hits:
        onsets.append((pos + pre) / rate)
        out.append(h)
        out.append(np.zeros(gap))
        pos += len(h) + gap
    return np.concatenate(out), onsets


def hit_map(cls, onsets, peaks_db=None):
    """A D0 hit map (hit_features.h schema 1) in which every hit is used."""
    from .common import WINDOW_MS
    hits = [{"onset_s": float(o), "peak_db": float(peaks_db[i]) if peaks_db is not None else -6.0, "used": True}
            for i, o in enumerate(onsets)]
    return {"schema": 1, "class": cls, "window_ms": WINDOW_MS[cls], "hits": hits}
