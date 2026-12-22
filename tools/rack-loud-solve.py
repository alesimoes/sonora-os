#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Closed-loop solve of the Master Finisher `loud` param (plan
finisher.role_rack section 11d M4, ADR-0356 s.16): bounce, measure integrated
LUFS / crest400 / LRA with sonora-analyze, secant-search `loud` (0-200 %,
start 100 %) toward the acceptance target LUFS, stop within 0.3 LU or after 4
bounces, leave the best measured value on the Master insert.

  rack-loud-solve.py SESSION_DIR --master-insert ID [--targets targets.json]
                     [--target-lufs N] [--target-key full_mix.main.all]
                     [--cli sonora-cli] [--analyze sonora-analyze] [--dry-run]

The target is the acceptance target of the targets json (key "I"), never a
value taken from the owner's bounce. The tool drives a running engine: it is
for the G4 run, on a session the tester owns. Each trial is one
insert.set_params on the Master insert with the single param `loud`, outside
undo by design (the engine switch and SetInsertParams are not undoable).

A LUFS fit on one programme is not an acceptance: the report never says
"within tolerance"; it lists crest400 and LRA against plan 0b (+-1.0 dB,
+-1.0 LU) and says a second programme (per-role stems) is still needed.
"""
import argparse
import json
import os
import subprocess
import sys

LOUD_MIN, LOUD_MAX, LOUD_START = 0.0, 200.0, 100.0
LUFS_TOL = 0.3       # LU, stop rule
MAX_ITER = 4         # bounces, the warm-up not counted
ASSUMED_SLOPE = 0.03  # LU per % until two points exist (plan 11d test 1: +1.5 LU at 100 %)
FLAT_SLOPE = 1e-4     # LU per %: below this the curve gives no information
CREST_TOL, LRA_TOL = 1.0, 1.0


def clamp(x, lo=LOUD_MIN, hi=LOUD_MAX):
    return max(lo, min(hi, x))


def next_loud(history, target):
    """Next trial from [(loud, lufs), ...]; None when the curve is flat
    (no information, so no step). One point: the assumed slope; two or more:
    the secant through the last two points with distinct loud."""
    loud, lufs = history[-1]
    slope = ASSUMED_SLOPE
    if len(history) > 1:
        (l0, y0), (l1, y1) = history[-2], history[-1]
        if l1 == l0:
            return None
        slope = (y1 - y0) / (l1 - l0)
        if slope < FLAT_SLOPE:
            return None
    return clamp(loud + (target - lufs) / slope)


def stop_reason(history, target):
    """'converged', 'max_iterations' or None."""
    if history and abs(history[-1][1] - target) <= LUFS_TOL + 1e-9:
        return "converged"
    if len(history) >= MAX_ITER:
        return "max_iterations"
    return None


def best_of(history, target):
    return min(history, key=lambda h: abs(h[1] - target))


def solve(measure_at, target, start=LOUD_START):
    """measure_at(loud) -> dict(lufs, crest400, lra). Returns (rows, reason)."""
    rows, history, loud = [], [], clamp(start)
    while True:
        m = measure_at(loud)
        history.append((loud, m["lufs"]))
        rows.append({"iter": len(rows) + 1, "loud": loud, **m})
        reason = stop_reason(history, target)
        if reason:
            return rows, reason
        nxt = next_loud(history, target)
        if nxt is None:
            return rows, "flat"
        if any(abs(nxt - h[0]) < 1e-9 for h in history):
            # clamped onto a value already measured: the target is out of reach.
            return rows, "limit"
        loud = nxt


def table(rows):
    out = ["iter  loud %   LUFS     crest400 dB  LRA LU"]
    for r in rows:
        out.append("%4d  %6.1f  %7.2f  %11.2f  %6.2f" % (r["iter"], r["loud"], r["lufs"], r["crest400"], r["lra"]))
    return "\n".join(out)


def verdict(rows, reason, target, ref):
    """Honest text: LUFS fit, crest400 and LRA against plan 0b, and the
    standing second-programme requirement."""
    best = best_of([(r["loud"], r["lufs"]) for r in rows], target)
    r = next(x for x in rows if x["loud"] == best[0] and x["lufs"] == best[1])
    lines = ["stop: %s; best loud %.1f %% at %.2f LUFS (target %.2f, off %+.2f LU)"
             % (reason, r["loud"], r["lufs"], target, r["lufs"] - target)]
    if reason in ("flat", "limit", "max_iterations"):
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


def load_target(path, key):
    with open(path, "r", encoding="utf-8") as f:
        node = json.load(f)
    for part in key.split("."):
        node = node[part]
    return node


def run(cmd):
    p = subprocess.run(cmd, capture_output=True)
    if p.returncode != 0:
        raise RuntimeError("%s failed (%d): %s" % (cmd[0], p.returncode, p.stderr.decode(errors="replace")[:300]))
    return p.stdout.decode()


def parse_measure(text):
    ld = json.loads(text)["loudness"]
    return {"lufs": float(ld["integrated_lufs"]), "crest400": float(ld["crest400_db"]), "lra": float(ld["lra_lu"])}


def set_loud_args(cli, insert, loud):
    body = {"insert": insert, "params": [{"id": "loud", "value": round(loud, 3)}],
            "reason": "rack-loud-solve trial"}
    return [cli, "insert.set_params", "--json", json.dumps(body)]


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("session")
    ap.add_argument("--master-insert", required=True, help="engine id of the Master Finisher insert")
    ap.add_argument("--targets", default="brain/research/2026-12-20-role-profiles-from-the-mix.json")
    ap.add_argument("--target-key", default="full_mix.main.all")
    ap.add_argument("--target-lufs", type=float, help="override the targets json (acceptance target only)")
    ap.add_argument("--cli", default="sonora-cli")
    ap.add_argument("--analyze", default="sonora-analyze")
    ap.add_argument("--dry-run", action="store_true", help="print the commands, run nothing")
    a = ap.parse_args(argv)
    ref = {}
    try:
        node = load_target(a.targets, a.target_key)
        ref = {"crest400": node.get("crest400"), "lra": node.get("LRA")}
        target = a.target_lufs if a.target_lufs is not None else float(node["I"])
    except (OSError, KeyError, ValueError, TypeError) as e:
        if a.target_lufs is None:
            print("error: no target LUFS (%s)" % e, file=sys.stderr)
            return 2
        target = a.target_lufs
    wav = os.path.join(a.session, "loud-solve.wav")
    bounce = [a.cli, "mix.bounce", "--out", wav]
    meas = [a.analyze, "measure", wav]
    if a.dry_run:
        print("\n".join(" ".join(c) for c in (bounce, set_loud_args(a.cli, a.master_insert, LOUD_START), bounce, meas)))
        return 0

    def measure_at(loud):
        run(set_loud_args(a.cli, a.master_insert, loud))
        run(bounce)
        return parse_measure(run(meas))

    try:
        run(bounce)  # warm-up: the first bounce after a load can be nearly silent; discarded
        rows, reason = solve(measure_at, target)
        text, best = verdict(rows, reason, target, ref)
        if rows[-1]["loud"] != best["loud"]:
            run(set_loud_args(a.cli, a.master_insert, best["loud"]))
    except (RuntimeError, OSError, ValueError, KeyError) as e:
        print("error: %s" % e, file=sys.stderr)
        return 1
    print(table(rows))
    print(text)
    return 0 if reason == "converged" else 3


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
