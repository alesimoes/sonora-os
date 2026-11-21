# SPDX-License-Identifier: GPL-3.0-or-later
"""Per-hit features, the gates of ADR-0325 §1 (drum_features.h) and the verdict rows.

The trainer's own measurement of the eight drum families, on hits laid out as
gen.py / hits.py do (onset at PRE_MS). The report rows it writes mirror
ADR-0323's FeatureRow so the window can show them; the C++ analysis
(slice D1d) measures the same families on its own and is the judge at Verify.
Mean over the hits, each hit loudness-normalised first (plan §1.2 gate text).

Not twinned to the C++ extractor line by line: a difference between the two is
a finding for D1d, never hidden here. Documented choices: fine spectrum bands
are 1/12 octave from 30 Hz (104), power-averaged over hits and compared only
where the reference is within 60 dB of its own peak; T-20 is read off a 5 ms
RMS envelope.
"""
import numpy as np

from .common import RATE, pre_samples

N_BANDS = 104
FLOOR_DB = 60.0

BODY_RANGE = {"kick": (35.0, 150.0), "snare": (120.0, 350.0)}
# Where the body mode has settled (a kick's pitch sweep is over): f0 and its harmonics are read here.
BODY_SEG_MS = {"kick": (30.0, 130.0), "snare": (3.0, 70.0)}
BODY_LEVEL_BAND ={"kick": (40.0, 200.0), "snare": (120.0, 400.0)}
CLICK_BAND = {"kick": (2000.0, 6000.0), "snare": (2000.0, 10000.0)}


def _norm(hits):
    e = np.sqrt(np.mean(hits ** 2, axis=1, keepdims=True)) + 1e-12
    return hits / e


def _band_db(power, f, lo, hi, total):
    sel = (f >= lo) & (f < hi)
    return 10.0 * np.log10(power[sel].sum() / total + 1e-20)


def fine_spectrum_db(hits, rate=RATE):
    """[104] mean power of the loudness-normalised hits per 1/12-octave band, dB."""
    x = _norm(hits)
    n = x.shape[1]
    win = np.ones(n)
    fade = int(0.05 * rate)
    win[-fade:] = np.linspace(1.0, 0.0, fade)
    power = np.mean(np.abs(np.fft.rfft(x * win, axis=1)) ** 2, axis=0)
    f = np.fft.rfftfreq(n, 1.0 / rate)
    cdf = np.concatenate([[0.0], np.cumsum(power)])
    edges = 30.0 * 2.0 ** ((np.arange(N_BANDS + 1) - 0.5) / 12.0)
    # Bin-fractional position of each edge so a band narrower than a bin still gets its share.
    pos = edges / (rate / n)
    at = np.interp(pos, np.arange(len(cdf)), cdf)
    band = np.maximum(np.diff(at), 1e-30)
    return 10.0 * np.log10(band)


def _peak_freq(seg, lo, hi, rate):
    n = 1 << 17
    sp = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), n=n))
    f = np.fft.rfftfreq(n, 1.0 / rate)
    sel = np.where((f >= lo) & (f <= hi))[0]
    k = sel[np.argmax(sp[sel])]
    if 0 < k < len(sp) - 1:  # parabolic interpolation on the log magnitude
        a, b, c = np.log(sp[k - 1] + 1e-20), np.log(sp[k] + 1e-20), np.log(sp[k + 1] + 1e-20)
        d = 0.5 * (a - c) / (a - 2 * b + c + 1e-20)
        return float((k + d) * rate / n)
    return float(f[k])


def _t20_ms(x, rate):
    hop = int(0.001 * rate)
    win = int(0.005 * rate)
    p = np.convolve(x ** 2, np.ones(win) / win, mode="same")[::hop]
    db = 10.0 * np.log10(p + 1e-20)
    k = int(np.argmax(db))
    below = np.where(db[k:] <= db[k] - 20.0)[0]
    return float((below[0] if len(below) else len(db) - k) * 1000.0 * hop / rate)


def _rise_ms(x, rate):
    a = np.convolve(np.abs(x), np.ones(max(1, int(0.0002 * rate))) / max(1, int(0.0002 * rate)), mode="same")
    k = int(np.argmax(a[:int(0.03 * rate) + pre_samples(rate)]))
    peak = a[k]
    lo = np.where(a[:k + 1] >= 0.1 * peak)[0]
    hi = np.where(a[:k + 1] >= 0.9 * peak)[0]
    return float((hi[0] - lo[0]) * 1000.0 / rate) if len(lo) and len(hi) else 0.0


def _harmonic_db(seg, f0, k, rate):
    n = 1 << 17
    sp = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), n=n))
    f = np.fft.rfftfreq(n, 1.0 / rate)
    sel = (f >= k * f0 * 0.96) & (f <= k * f0 * 1.04)
    base = (f >= f0 * 0.96) & (f <= f0 * 1.04)
    return float(20.0 * np.log10(sp[sel].max() / (sp[base].max() + 1e-20) + 1e-20))


def hit_features(hits, cls, rate=RATE):
    """{family: {value: float | list}} of the hits' means (hits: [N, L], onset at PRE_MS)."""
    pre = pre_samples(rate)
    x = _norm(hits)
    rows = {k: [] for k in ("rise", "prom", "f0", "body", "sub", "click", "flat", "ring", "t20", "crest", "h2", "h3")}
    for h in x:
        post = h[pre:]
        n = len(post)
        power = np.abs(np.fft.rfft(post)) ** 2
        f = np.fft.rfftfreq(n, 1.0 / rate)
        total = power.sum()
        rows["rise"].append(_rise_ms(h, rate))
        k50 = pre + int(0.05 * rate)
        peak = np.max(np.abs(h))
        rows["prom"].append(20.0 * np.log10(peak / (np.sqrt(np.mean(h[pre:k50] ** 2)) + 1e-12)))
        seg = h[pre + int(BODY_SEG_MS[cls][0] * 1e-3 * rate):pre + int(BODY_SEG_MS[cls][1] * 1e-3 * rate)]
        f0 = _peak_freq(seg, *BODY_RANGE[cls], rate)
        rows["f0"].append(f0)
        rows["body"].append(_band_db(power, f, *BODY_LEVEL_BAND[cls], total))
        if cls == "kick":
            rows["sub"].append(_band_db(power, f, 20.0, 60.0, total))
        lo, hi = CLICK_BAND[cls]
        rows["click"].append(_band_db(power, f, lo, hi, total))
        band = power[(f >= lo) & (f < hi)] + 1e-30
        rows["flat"].append(float(np.exp(np.mean(np.log(band))) / np.mean(band)))
        if cls == "snare":
            late = h[pre + int(0.08 * rate):]
            lp = np.abs(np.fft.rfft(late)) ** 2
            lf = np.fft.rfftfreq(len(late), 1.0 / rate)
            rows["ring"].append(_band_db(lp, lf, 200.0, 1000.0, total))
        rows["t20"].append(_t20_ms(h, rate))
        rows["crest"].append(20.0 * np.log10(peak / (np.sqrt(np.mean(h ** 2)) + 1e-12)))
        rows["h2"].append(_harmonic_db(seg, f0, 2, rate))
        rows["h3"].append(_harmonic_db(seg, f0, 3, rate))
    m = {k: (float(np.mean(v)) if v else None) for k, v in rows.items()}
    feats = {
        "attack": {"rise_ms": m["rise"], "prominence_db": m["prom"]},
        "body": {"f0_hz": m["f0"], "level_db": m["body"]},
        "click_wires": {"level_db": m["click"], "flatness": m["flat"]},
        "decay": {"t20_ms": m["t20"]},
        "hit_spectrum": {"fine_db": fine_spectrum_db(hits, rate)},
        "saturation": {"crest_db": m["crest"], "h2_h3_db": [m["h2"], m["h3"]]},
    }
    if cls == "kick":
        feats["sub"] = {"level_db": m["sub"]}
    else:
        feats["ring"] = {"level_db": m["ring"]}
    return feats


# ---- gates (drum_features.h) -------------------------------------------------

# family, value, metric, mode M, S, C
_GATES = {
    ("attack", "rise_ms"): ("abs", 1.0, 0.5, 0.5),
    ("attack", "prominence_db"): ("abs", 1.5, 1.0, 1.0),
    ("body", "level_db"): ("abs", 2.0, 1.5, 1.5),
    ("sub", "level_db"): ("abs", 2.0, 1.5, 1.5),
    ("click_wires", "level_db"): ("abs", 2.0, 1.5, 1.5),
    ("click_wires", "flatness"): ("abs", 0.05, 0.05, 0.05),
    ("ring", "level_db"): ("abs", 3.0, 3.0, 3.0),
    ("decay", "t20_ms"): ("rel", 0.15, 0.10, 0.05),
    ("hit_spectrum", "fine_db"): ("rms", 1.5, 1.0, 0.5),
    ("saturation", "crest_db"): ("abs", 1.5, 1.0, 1.0),
    ("saturation", "h2_h3_db"): ("max", 3.0, 2.0, 2.0),
    ("body", "f0_hz"): ("rel", 0.03, 0.03, 0.03),
}
_MODE_COL = {"mix": 1, "isolated": 2, "capture": 3}
UNITS = {"rise_ms": "ms", "prominence_db": "dB", "level_db": "dB", "flatness": "ratio", "t20_ms": "%",
         "fine_db": "dB", "crest_db": "dB", "h2_h3_db": "dB", "f0_hz": "%"}


def _residual(kind, ref, got):
    if kind == "abs":
        return abs(got - ref)
    if kind == "rel":
        return abs(got - ref) / max(abs(ref), 1e-9)
    ref, got = np.asarray(ref, dtype=float), np.asarray(got, dtype=float)
    if kind == "max":
        return float(np.max(np.abs(got - ref)))
    keep = ref > ref.max() - FLOOR_DB          # bands within 60 dB of the reference's own peak
    d = (got - ref)[keep]
    return float(np.sqrt(np.mean((d - d.mean()) ** 2)))   # RmsMeanRemoved: level is not the spectrum


def compare(ref, got, cls, mode, voice=False):
    """FeatureRow dicts: residual, gate, passed, reason. Body f0 is gated only with Voice in S/C (ADR-0326 §3)."""
    rows = []
    col = _MODE_COL[mode]
    for (fam, val), spec in _GATES.items():
        if fam not in ref or val not in ref[fam] or fam not in got:
            continue
        kind, gate = spec[0], spec[col]
        resid = _residual(kind, ref[fam][val], got[fam][val])
        if (fam, val) == ("body", "f0_hz"):
            if mode == "mix" or not voice:
                rows.append({"name": f"{fam}.{val}", "unit": UNITS[val], "residual": float(resid) * 100.0,
                             "gate": 0.0, "passed": False,
                             "reason": "residual only: processing cannot move a drum's tuning; only Voice can reach it"})
                continue
        if kind == "rel":
            resid, gate_v = resid * 100.0, gate * 100.0
        else:
            gate_v = gate
        ok = bool(resid <= gate_v)
        rows.append({"name": f"{fam}.{val}", "unit": UNITS[val], "residual": float(resid), "gate": float(gate_v),
                     "passed": ok, "reason": "" if ok else f"{resid:.2f} over the {gate_v:.2f} gate"})
    return rows


def esr(target, pred):
    return float(np.sum((target - pred) ** 2) / (np.sum(target ** 2) + 1e-20))
