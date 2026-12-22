# SPDX-License-Identifier: GPL-3.0-or-later
"""Pure core of the Master `tilt` step of tools/rack-loud-solve.py (plan
finisher.role_rack section 11e item 3, ADR-0356 s.17): the high-band excess of
the rack's own bounce against a target spectrum, the one-shot tilt value, and
the report lines that must never be left out. No I/O except the target file.

Sign: excess e = rack level minus target level (positive = rack stronger),
which is minus the `gain_db` of `sonora-analyze compare` (target minus rack).
Both spectra are the `bands` of `sonora-analyze measure`, which are normalised
by integrated LUFS, so the overall level offset is already removed.
"""
import json

BAND_LO_HZ, BAND_HI_HZ = 4500.0, 14500.0
SHELF_MEAN_RESPONSE = 0.8   # assumed mean response of the shelf over 4.5-14.5 kHz
TILT_DB_PER_PCT = 0.06      # ADR-0356 s.17
SHELF_LIMIT_DB = 6.0        # = 100 % * 0.06
TILT_MIN, TILT_MAX = -100, 100
CENTER_TOL = 0.03           # relative: a target band must sit on the rack's band


def load_spectrum(path, key=""):
    """[(center_hz, level_db)] from the node `key` of a JSON file that holds
    `bands` as `sonora-analyze measure` writes them."""
    with open(path, "r", encoding="utf-8") as f:
        node = json.load(f)
    for part in [p for p in key.split(".") if p]:
        node = node[part]
    return bands_of(node)


def bands_of(report):
    return [(float(b["center_hz"]), float(b["level_db"])) for b in report["bands"]
            if not b.get("cut_here")]


def high_excess(rack, target, lo=BAND_LO_HZ, hi=BAND_HI_HZ):
    """Mean of rack minus target over the bands in [lo, hi]. Returns (e, n);
    n is the number of bands used (0 and e None when none match)."""
    diffs = []
    for fc, lvl in rack:
        if not lo <= fc <= hi:
            continue
        near = min(target, key=lambda t: abs(t[0] - fc), default=None)
        if near is not None and abs(near[0] - fc) <= CENTER_TOL * fc:
            diffs.append(lvl - near[1])
    return (sum(diffs) / len(diffs), len(diffs)) if diffs else (None, 0)


def tilt_for(excess):
    """(tilt %, shelf gain dB, saturated) for the one-shot step."""
    raw = -excess / SHELF_MEAN_RESPONSE
    g = max(-SHELF_LIMIT_DB, min(SHELF_LIMIT_DB, raw))
    tilt = max(TILT_MIN, min(TILT_MAX, int(round(g / TILT_DB_PER_PCT))))
    return tilt, g, abs(raw) >= SHELF_LIMIT_DB


def no_ceiling(guard_on, trim, tilt, loud):
    """True when the report must say no true-peak ceiling is active: guard
    off and a Trim above 0 dB, or a tilt other than 0 with loud 0."""
    return (not guard_on) and (trim > 0 or (tilt != 0 and loud == 0))


def tilt_lines(source, e0, tilt, gain, saturated, e1, tol_db=None):
    """Report lines of the tilt step. e1 None = not re-measured."""
    out = ["tilt %+d %% (shelf %+.2f dB wanted): rack's high-band (4.5-14.5 kHz) mean excess %+.2f dB against %s"
           % (tilt, gain, e0, source),
           "the 0.8 mean shelf response is an assumption; the residual below is its check"]
    if e1 is not None:
        out.append("residual excess after the one tilt step: %+.2f dB (no second tilt iteration: it would fit the same bounce)" % e1)
        if tol_db is not None and abs(e1) > tol_db:
            out.append("residual excess %+.2f dB is above the band tolerance %.1f dB: stopped, not iterated" % (e1, tol_db))
    if saturated:
        out.append("tilt saturates at %+d %%: the residual is the role balance, not the Master" % tilt)
    return out
