# SPDX-License-Identifier: GPL-3.0-or-later
"""The hit map (ADR-0325 §1, hit_features.h schema 1) and cutting aligned hits from a region.

Onsets in the map come from the analysis (D1c) at its own resolution, so each
is re-aligned here on the audio: the first sample where the 0.2 ms smoothed
magnitude reaches 10 % of the peak found within 30 ms after the mapped time.
The cut keeps PRE_MS of lead-in. A hit whose window runs past the audio is
zero-padded; a map entry that is not `used` is never cut.
"""
import json

import numpy as np

from .common import CLASSES, RATE, WINDOW_MS, hit_samples, pre_samples

MIN_CLEAN_HITS = 4   # kMinCleanHits (hit_features.h)


class HitMapError(ValueError):
    pass


def parse_hit_map(text):
    """The D0 schema, refused with a sentence when it is not (no silent repair)."""
    try:
        doc = json.loads(text)
    except json.JSONDecodeError as e:
        raise HitMapError(f"hit map is not JSON: {e}") from e
    if not isinstance(doc, dict):
        raise HitMapError("hit map is not an object")
    extra = set(doc) - {"schema", "class", "window_ms", "hits"}
    if extra:
        raise HitMapError(f"hit map: unknown key {sorted(extra)[0]}")
    if doc.get("schema") != 1:
        raise HitMapError("hit map: unsupported schema")
    if doc.get("class") not in CLASSES:
        raise HitMapError("hit map: class must be kick or snare")
    hits = doc.get("hits")
    if not isinstance(hits, list):
        raise HitMapError("hit map: hits missing or not an array")
    last = -1.0
    for h in hits:
        if not isinstance(h, dict) or not isinstance(h.get("used"), bool) or \
                not isinstance(h.get("onset_s"), (int, float)) or not isinstance(h.get("peak_db"), (int, float)):
            raise HitMapError("hit map: a hit needs onset_s, peak_db and used")
        if h["onset_s"] < 0 or h["onset_s"] <= last:
            raise HitMapError("hit map: onsets must increase and not be negative")
        if h["used"] == bool(h.get("reason")):
            raise HitMapError("hit map: an unused hit needs a reason, a used one none")
        last = h["onset_s"]
    return doc


def read_hit_map(path):
    with open(path, encoding="utf-8") as f:
        return parse_hit_map(f.read())


def refine_onset(audio, t0, rate=RATE):
    """The aligned onset (samples) near the mapped time t0 (s)."""
    k = int(t0 * rate)
    lo, hi = max(0, k - int(0.010 * rate)), min(len(audio), k + int(0.030 * rate))
    seg = np.abs(audio[lo:hi].astype(np.float64))
    if len(seg) == 0:
        return k
    w = max(1, int(0.0002 * rate))
    sm = np.convolve(seg, np.ones(w) / w, mode="same")
    above = np.where(sm >= 0.1 * sm.max())[0]
    return lo + int(above[0]) if len(above) else k


def cut_hits(audio, hit_map, cls, offset_s=0.0, rate=RATE, onsets_from=None):
    """[N, L] float64 hits of the `used` entries; onset at pre_samples(); level kept (not normalised).

    onsets_from: another recording of the same hits (the raw track for its print) that decides where each
    hit starts, so a pair is cut at the same samples.
    """
    if hit_map["class"] != cls:
        raise HitMapError(f"hit map is for {hit_map['class']}, the fit is for {cls}")
    length, pre = hit_samples(cls, rate), pre_samples(rate)
    audio = np.asarray(audio, dtype=np.float64)
    locate = audio if onsets_from is None else np.asarray(onsets_from, dtype=np.float64)
    out = []
    for h in hit_map["hits"]:
        if not h["used"]:
            continue
        on = refine_onset(locate, h["onset_s"] - offset_s, rate)
        start = on - pre
        seg = np.zeros(length)
        a, b = max(0, start), min(len(audio), start + length)
        if b > a:
            seg[a - start:b - start] = audio[a:b]
        out.append(seg)
    return np.stack(out) if out else np.zeros((0, length))


def split_hits(n, held_out=0.2):
    """Indices (train, held-out): every fifth hit is held out, so the split is deterministic and spread."""
    step = max(2, int(round(1.0 / held_out)))
    held = [i for i in range(n) if i % step == step - 1]
    train = [i for i in range(n) if i not in held]
    return train, held


def window_ms(cls):
    return WINDOW_MS[cls]
