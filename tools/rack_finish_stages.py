# SPDX-License-Identifier: GPL-3.0-or-later
"""The four planners of tools/rack-finish-solve (plan finisher.role_rack 11h,
section 5.6): air, guitar high cut, width, notes. Each takes one measured
`sonora-analyze compare` report (rack = B; band gain_db = A - B, NEGATIVE =
RACK STRONGER, so the change to ask of the rack IS gain_db) and the current
parameters, and returns the parameters to write plus the error before and
after in its model. No engine, no I/O."""
import math

import rack_finish_model as m

AIR_LO, AIR_HI = 8000.0, 20000.0
NOTE_LO, NOTE_HI = 40.0, 16000.0
MIN_NOTE_DB = 1.0
NOTE_SLOTS = (1, 2, 3)  # slot 4 belongs to the Air stage's bell
MATCH_OCT = 1.0 / 3.0
STEREO_FIT = (("<150", 80.0), ("150-400", 245.0), ("0.4-2k", 900.0))

AIR_SEED = {"air": -11.0, "air_hz": 14000.0, "hicut_hz": 22000.0, "hicut_slope": 1.0,
            "note4_hz": 9900.0, "note4_db": 6.0, "note4_q": 2.5}
GUITAR_HICUT_SEED = {"guitar_bus": 9000.0, "guitar_base": 8500.0, "guitar_riff": 8500.0}
WIDTH_SEED = {"mono_hz": 150.0, "width_hz": 400.0, "width_low": 200.0, "width_high": 90.0}

AIR_SPECS = dict(m.MASTER_SPECS)
AIR_SPECS["note4_hz"] = m.Spec(6000.0, 14000.0, 9900.0, log=True)
AIR_SPECS["note4_q"] = m.Spec(1.0, 6.0, 2.5, log=True)


def usable(bands, lo, hi):
    """Bands inside [lo, hi] that hold signal (a cut_here band may only be cut)."""
    return [b for b in bands if lo <= b["center_hz"] <= hi and not b.get("cut_here")]


def finite_gain(b):
    return math.isfinite(float(b["gain_db"]))


def is_neutral_air(cur):
    return abs(cur["air"]) < 0.05 and abs(cur["note4_db"]) < 0.05 and cur["hicut_hz"] >= 21999.0


def plan_air(bands, cur):
    """(params, before, after): rms error over 8-20 kHz. Seeded with the research
    fit when the stage is still neutral, else started from what is set."""
    use = usable(bands, AIR_LO, AIR_HI)
    if not use:
        return {}, 0.0, 0.0
    start = dict(cur)
    if is_neutral_air(cur):
        start.update(AIR_SEED)
    base = {b["center_hz"]: m.master_db(b["center_hz"], cur) for b in use}

    def error(p):
        return [b["gain_db"] - (m.master_db(b["center_hz"], p) - base[b["center_hz"]]) for b in use]
    free = ("air", "air_hz", "hicut_hz", "hicut_slope", "note4_hz", "note4_db", "note4_q")
    fit, cost, _ = m.coordinate_search(error, start, AIR_SPECS, free)
    before = rms([b["gain_db"] for b in use])
    return {k: fit[k] for k in free}, before, math.sqrt(cost / len(use))


def plan_hicut(bands, cur, seed_hz):
    """Track hicut_hz at 48 dB/oct on 8-20 kHz."""
    use = usable(bands, AIR_LO, AIR_HI)
    if not use:
        return {}, 0.0, 0.0
    start = dict(cur, hicut_slope=2.0)
    if cur["hicut_hz"] >= 21999.0:
        start["hicut_hz"] = seed_hz
    base = {b["center_hz"]: m.hicut_db(b["center_hz"], cur["hicut_hz"], cur["hicut_slope"]) for b in use}

    def error(p):
        return [b["gain_db"] - (m.hicut_db(b["center_hz"], p["hicut_hz"], p["hicut_slope"]) - base[b["center_hz"]])
                for b in use]
    fit, cost, _ = m.coordinate_search(error, start, m.TRACK_SPECS, ("hicut_hz",))
    return {"hicut_hz": fit["hicut_hz"], "hicut_slope": 2.0}, rms([b["gain_db"] for b in use]), math.sqrt(cost / len(use))


def rms(xs):
    return math.sqrt(sum(x * x for x in xs) / len(xs)) if xs else 0.0


def stereo_by_name(stereo):
    return {b["name"]: b for b in stereo.get("bands", [])}


def width_errors(rack, ref):
    """Per fitted band: (name, corr error, S/M error) as reference minus rack."""
    r, t = stereo_by_name(rack), stereo_by_name(ref)
    return [(n, t[n]["correlation"] - r[n]["correlation"], t[n]["side_mid_db"] - r[n]["side_mid_db"])
            for n, _ in STEREO_FIT if n in r and n in t]


def plan_width(rack, ref, cur):
    """Fit mono_hz, width_low, width_high (width_hz fixed at its seed) so that the
    predicted S/M and correlation of the three low bands meet the reference's."""
    r, t = stereo_by_name(rack), stereo_by_name(ref)
    names = [(n, f) for n, f in STEREO_FIT if n in r and n in t]
    if not names:
        return {}, 0.0, 0.0
    start = dict(cur)
    if abs(cur["width_low"] - 100) < 0.5 and abs(cur["width_high"] - 100) < 0.5 and cur["mono_hz"] <= m.MONO_OFF_HZ + 0.5:
        start.update(WIDTH_SEED)
    now = {n: m.side_gain_db(f, cur) for n, f in names}

    def error(p):
        out = []
        for n, f in names:
            sm = r[n]["side_mid_db"] + m.side_gain_db(f, p) - now[n]
            corr = r[n]["correlation"] + m.corr_of(sm) - m.corr_of(r[n]["side_mid_db"])
            out += [t[n]["side_mid_db"] - sm, (t[n]["correlation"] - corr) / 0.05]
        return out
    before = rms(error(cur))
    fit, cost, _ = m.coordinate_search(error, start, m.TRACK_SPECS, ("mono_hz", "width_low", "width_high"))
    return {k: fit[k] for k in ("mono_hz", "width_hz", "width_low", "width_high")}, before, math.sqrt(cost / (2 * len(names)))


def smooth(bands):
    """3-point mean over neighbouring grid bands (1/6 oct grid ~ 1/2 oct window)."""
    g = [float(b["gain_db"]) if not b.get("cut_here") else 0.0 for b in bands]
    out = []
    for i in range(len(g)):
        w = g[max(0, i - 1):i + 2]
        out.append(sum(w) / len(w))
    return out


def peak_width_oct(freqs, vals, i):
    """Width in octaves where |value| stays above half the peak (the -3 dB width
    of a bell is where its dB gain has halved), interpolated on log frequency."""
    half, sign = abs(vals[i]) / 2.0, 1.0 if vals[i] > 0 else -1.0

    def edge(step):
        j = i
        while 0 <= j + step < len(vals) and sign * vals[j + step] > half:
            j += step
        k = j + step
        if not 0 <= k < len(vals):
            return math.log2(freqs[j])
        a, b = sign * vals[j], sign * vals[k]
        frac = (a - half) / (a - b) if a != b else 0.0
        return math.log2(freqs[j]) + frac * (math.log2(freqs[k]) - math.log2(freqs[j]))
    return max(edge(1) - edge(-1), 0.1)


def q_of(width_oct):
    return min(12.0, max(0.5, 1.0 / (2.0 * math.sinh(math.log(2.0) / 2.0 * width_oct))))


def peaks(bands, min_db=MIN_NOTE_DB):
    """[(hz, residual dB, Q)] of the local extrema of the smoothed diff, largest first."""
    sel = [(b, s) for b, s in zip(bands, smooth(bands)) if NOTE_LO <= b["center_hz"] <= NOTE_HI]
    freqs = [b["center_hz"] for b, _ in sel]
    vals = [s for _, s in sel]
    found = []
    for i, v in enumerate(vals):
        nb = [vals[j] for j in (i - 1, i + 1) if 0 <= j < len(vals)]
        if abs(v) >= min_db and all(abs(v) >= abs(x) for x in nb) and not sel[i][0].get("cut_here"):
            found.append((freqs[i], v, q_of(peak_width_oct(freqs, vals, i))))
    return sorted(found, key=lambda p: (-abs(p[1]), p[0]))


def plan_notes(bands, cur, min_db=MIN_NOTE_DB):
    """(params, before, after) for note slots 1-3. A peak within 1/3 octave of a
    note already set adjusts that note by the residual (this is also the refine
    round); another takes a free slot, 4 peaks beyond the free slots are left."""
    pk = peaks(bands, min_db)
    spec = m.MASTER_SPECS
    out, used = {}, set()
    for hz, resid, q in pk:
        slot = next((n for n in NOTE_SLOTS if n not in used and abs(cur["note%d_db" % n]) > 0.05
                     and abs(math.log2(hz / cur["note%d_hz" % n])) <= MATCH_OCT), None)
        if slot is not None:
            out["note%d_db" % slot] = spec["note%d_db" % slot].clamp(cur["note%d_db" % slot] + resid)
        else:
            slot = next((n for n in NOTE_SLOTS if n not in used and abs(cur["note%d_db" % n]) <= 0.05), None)
            if slot is None:
                continue
            out.update({"note%d_hz" % slot: spec["note%d_hz" % slot].clamp(hz),
                        "note%d_db" % slot: spec["note%d_db" % slot].clamp(resid),
                        "note%d_q" % slot: spec["note%d_q" % slot].clamp(q)})
        used.add(slot)
    use = [b["gain_db"] for b in bands if NOTE_LO <= b["center_hz"] <= NOTE_HI and not b.get("cut_here")]
    return out, rms(use), after_notes(bands, cur, out)


def after_notes(bands, cur, new):
    p = dict(cur, **new)
    use = [b for b in bands if NOTE_LO <= b["center_hz"] <= NOTE_HI and not b.get("cut_here")]
    return rms([b["gain_db"] - (m.master_db(b["center_hz"], p) - m.master_db(b["center_hz"], cur)) for b in use])
