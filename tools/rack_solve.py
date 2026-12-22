# SPDX-License-Identifier: GPL-3.0-or-later
"""The pure LUFS solve of tools/rack-loud-solve.py (secant on one param, stop
rule, table, verdict), split out to keep that file small. No I/O."""
LOUD_MIN, LOUD_MAX, LOUD_START = 0.0, 200.0, 100.0
TRIM_MIN, TRIM_MAX = -12.0, 0.0  # the solve only goes down with Trim; up is `loud`
TRIM_SLOPE = 1.0     # LU per dB: a gain stage after the last level measure
LUFS_TOL = 0.3       # LU, stop rule
MAX_ITER = 4         # bounces, the warm-up not counted
ASSUMED_SLOPE = 0.03  # LU per % until two points exist (plan 11d test 1: +1.5 LU at 100 %)
FLAT_SLOPE = 1e-4     # LU per %: below this the curve gives no information
CREST_TOL, LRA_TOL = 1.0, 1.0


def clamp(x, lo=LOUD_MIN, hi=LOUD_MAX):
    return max(lo, min(hi, x))


def next_loud(history, target, lo=LOUD_MIN, hi=LOUD_MAX, slope0=ASSUMED_SLOPE):
    """Next trial from [(loud, lufs), ...]; None when the curve is flat
    (no information, so no step). One point: the assumed slope; two or more:
    the secant through the last two points with distinct loud."""
    loud, lufs = history[-1]
    slope = slope0
    if len(history) > 1:
        (l0, y0), (l1, y1) = history[-2], history[-1]
        if l1 == l0:
            return None
        slope = (y1 - y0) / (l1 - l0)
        if slope < FLAT_SLOPE:
            return None  # solve() tells flat from decreasing
    return clamp(loud + (target - lufs) / slope, lo, hi)


def _last_slope(history):
    if len(history) < 2 or history[-1][0] == history[-2][0]:
        return None
    return (history[-1][1] - history[-2][1]) / (history[-1][0] - history[-2][0])


def stop_reason(history, target):
    """'converged', 'max_iterations' or None."""
    if history and abs(history[-1][1] - target) <= LUFS_TOL + 1e-9:
        return "converged"
    if len(history) >= MAX_ITER:
        return "max_iterations"
    return None


def best_of(history, target):
    return min(history, key=lambda h: abs(h[1] - target))


def solve(measure_at, target, start=LOUD_START, key="loud", lo=LOUD_MIN, hi=LOUD_MAX,
          slope0=ASSUMED_SLOPE, seed=None, fixed=None):
    """measure_at(x) -> dict(lufs, crest400, lra), x being the `key` param
    (loud, or trim for the branch above target). `seed` is a measurement
    already taken at `start` (it counts as the first bounce); `fixed` is
    merged into every row (the other params as set). Returns (rows, reason)."""
    rows, history, loud = [], [], clamp(start, lo, hi)
    while True:
        m = seed if (seed is not None and not rows) else measure_at(loud)
        history.append((loud, m["lufs"]))
        rows.append({"iter": len(rows) + 1, key: loud, **(fixed or {}), **m})
        reason = stop_reason(history, target)
        if reason:
            return rows, reason
        nxt = next_loud(history, target, lo, hi, slope0)
        if nxt is None:
            slope = _last_slope(history)
            return rows, ("decreasing" if slope is not None and slope < -FLAT_SLOPE else "flat")
        if any(abs(nxt - h[0]) < 1e-9 for h in history):
            # clamped onto a value already measured: the target is out of reach.
            return rows, "limit"
        loud = nxt


def table(rows):
    if any("trim" in r for r in rows):
        out = ["iter  tilt %  trim dB  loud %   LUFS     crest400 dB  LRA LU"]
        for r in rows:
            out.append("%4d  %6.0f  %7.1f  %6.1f  %7.2f  %11.2f  %6.2f" % (
                r["iter"], r.get("tilt", 0.0), r["trim"], r["loud"], r["lufs"], r["crest400"], r["lra"]))
        return "\n".join(out)
    out = ["iter  loud %   LUFS     crest400 dB  LRA LU"]
    for r in rows:
        out.append("%4d  %6.1f  %7.2f  %11.2f  %6.2f" % (r["iter"], r["loud"], r["lufs"], r["crest400"], r["lra"]))
    return "\n".join(out)


def verdict(rows, reason, target, ref, key="loud"):
    """Honest text: LUFS fit, crest400 and LRA against plan 0b, and the
    standing second-programme requirement."""
    best = best_of([(r[key], r["lufs"]) for r in rows], target)
    r = next(x for x in rows if x[key] == best[0] and x["lufs"] == best[1])
    unit = "dB" if key == "trim" else "%"
    lines = ["stop: %s; best %s %.1f %s at %.2f LUFS (target %.2f, off %+.2f LU)"
             % (reason, key, r[key], unit, r["lufs"], target, r["lufs"] - target)]
    if reason in ("flat", "decreasing", "limit", "max_iterations"):
        lines.append("LUFS target NOT reached within %.1f LU" % LUFS_TOL)
    for name, key, tol, unit in (("crest400", "crest400", CREST_TOL, "dB"), ("LRA", "lra", LRA_TOL, "LU")):
        want = ref.get(key)
        if want is None:
            lines.append("%s %.2f %s: no target in the targets json, not judged" % (name, r[key], unit))
            continue
        d = r[key] - want
        lines.append("%s %.2f %s vs target %.2f (%+.2f): %s +-%.1f %s"
                     % (name, r[key], unit, want, d, "inside" if abs(d) <= tol else "OUT OF", tol, unit))
    lines.append("Single programme: this is a LUFS fit, not an acceptance. A second programme "
                 "(per-role stems) must also pass before anything is called within tolerance.")
    return "\n".join(lines), r
