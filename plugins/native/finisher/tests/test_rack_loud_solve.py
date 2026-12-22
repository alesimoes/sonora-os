# SPDX-License-Identifier: GPL-3.0-or-later
"""The pure parts of tools/rack-loud-solve.py (secant step, clamp, stop rule,
table, verdict) on fake LUFS(loud) curves; no engine. Usage: TOOL"""
import importlib.util
import sys

spec = importlib.util.spec_from_file_location("rls", sys.argv[1])
rls = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rls)


def check(cond, what):
    if not cond:
        print("FAIL: " + what)
        sys.exit(1)


def fake(fn):
    return lambda loud: {"lufs": fn(loud), "crest400": 11.0 - loud * 0.02, "lra": 4.0}


# Monotone curve: converges inside the stop band, fewer than 4 bounces.
rows, why = rls.solve(fake(lambda l: -12.0 + 0.02 * l), -10.0)
check(why == "converged" and abs(rows[-1]["lufs"] + 10.0) <= 0.3, "monotone converges: %s %s" % (why, rows))
check(rows[0]["loud"] == 100.0 and len(rows) <= 4, "starts at 100 and stops by 4")

# Clamp: the target is above what 200 % reaches; never leaves 0..200.
rows, why = rls.solve(fake(lambda l: -14.0 + 0.01 * l), -5.0)
check(all(0.0 <= r["loud"] <= 200.0 for r in rows), "clamp high")
check(why == "limit" and rows[-1]["loud"] == 200.0, "high limit reported: %s" % why)
rows, why = rls.solve(fake(lambda l: -6.0 + 0.01 * l), -20.0)
check(why == "limit" and rows[-1]["loud"] == 0.0, "low limit at 0: %s %s" % (why, rows))
check(rls.clamp(-5) == 0.0 and rls.clamp(500) == 200.0, "clamp fn")

# Non-convergence: a curve the secant cannot fit in 4 bounces (alternating slope).
curve = {100.0: -14.0}
rows, why = rls.solve(lambda l: {"lufs": -14.0 + 0.001 * l, "crest400": 9.0, "lra": 3.0}, -10.0)
check(why in ("max_iterations", "limit") and len(rows) <= 4, "non-convergence stops: %s" % why)
text, best = rls.verdict(rows, why, -10.0, {"crest400": 9.6, "lra": 3.4})
check("NOT reached" in text, "non-convergence says so")

# Flat curve: no information, no step, no division by zero.
rows, why = rls.solve(fake(lambda l: -12.0), -10.0)
check(why == "flat" and len(rows) == 2, "flat stops after 2: %s %s" % (why, len(rows)))
check(rls.next_loud([(100.0, -12.0), (100.0, -12.0)], -10.0) is None, "same loud twice: no step")

# Stop rule at the edge.
check(rls.stop_reason([(100.0, -10.3)], -10.0) == "converged", "0.3 LU inclusive")
check(rls.stop_reason([(100.0, -10.31)] * 3, -10.0) is None, "3 bounces go on")
check(rls.stop_reason([(100.0, -10.31)] * 4, -10.0) == "max_iterations", "4 bounces stop")

# Table and verdict: crest400 / LRA judged, "within tolerance" never claimed.
rows, why = rls.solve(fake(lambda l: -12.0 + 0.02 * l), -10.0)
t = rls.table(rows)
check(t.splitlines()[0].startswith("iter") and len(t.splitlines()) == len(rows) + 1, "table shape")
text, _ = rls.verdict(rows, why, -10.0, {"crest400": 7.0, "lra": 3.4})
check("OUT OF" in text and "crest400" in text, "crest400 out of tolerance is reported: " + text)
check("LRA 4.00 LU vs target 3.40 (+0.60): inside" in text, "LRA inside reported")
check("within tolerance" in text and "must also pass before anything is called within tolerance" in text
      and "NOT within" not in text.replace("NOT reached", ""), "no within-tolerance claim")
check("not judged" in rls.verdict(rows, why, -10.0, {})[0], "missing target not judged")

# Command shape: Master insert only, one param.
cmd = rls.set_loud_args("sonora-cli", "ins:1/2", 87.123456)
check(cmd[1] == "insert.set_params" and '"loud"' in cmd[3] and '"ins:1/2"' in cmd[3], "set command")
check(rls.parse_measure('{"loudness":{"integrated_lufs":-9.5,"crest400_db":8.0,"lra_lu":3.0}}')["lufs"] == -9.5, "parse")
print("ok")
