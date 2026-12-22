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


def near(a, b):
    return abs(a - b) < 1e-6


# Within 0.3 LU at the first trial: one row, converged, no step taken.
rows, why = rls.solve(fake(lambda l: -10.2), -10.0)
check(why == "converged" and len(rows) == 1 and rows[0]["loud"] == 100.0, "first trial converges: %s" % rows)

# Two trials: the first step uses the assumed slope (0.03 LU/%), exact value.
rows, why = rls.solve(fake(lambda l: -15.0 + 0.03 * l), -11.0)
check(why == "converged" and len(rows) == 2 and near(rows[1]["loud"], 100.0 + 1.0 / 0.03), "2 trials: %s" % rows)

# Three trials: step 1 off by 0.333 LU, then the secant is exact (slope 0.02).
rows, why = rls.solve(fake(lambda l: -12.0 + 0.02 * l), -11.0)
check(why == "converged" and len(rows) == 3, "3 trials: %s %s" % (why, rows))
check(near(rows[1]["loud"], 100.0 - 1.0 / 0.03) and near(rows[2]["loud"], 50.0), "secant values: %s" % rows)

# Decreasing curve (louder = quieter): no step, reason decreasing, not flat.
rows, why = rls.solve(fake(lambda l: -10.0 - 0.02 * l), -8.0)
check(why == "decreasing" and len(rows) == 2, "decreasing: %s" % why)

# A convex curve the secant cannot fit in 4 bounces: 4 rows, max_iterations.
rows, why = rls.solve(fake(lambda l: -20.0 + 10.0 * (l / 200.0) ** 4), -13.0)
check(why == "max_iterations" and len(rows) == 4 and all(0 < r["loud"] <= 200 for r in rows), "4 rows: %s %s" % (why, rows))

# Clamp: the target is above what 200 % reaches; never leaves 0..200.
rows, why = rls.solve(fake(lambda l: -14.0 + 0.01 * l), -5.0)
check(all(0.0 <= r["loud"] <= 200.0 for r in rows), "clamp high")
check(why == "limit" and rows[-1]["loud"] == 200.0, "high limit reported: %s" % why)
rows, why = rls.solve(fake(lambda l: -6.0 + 0.01 * l), -20.0)
check(why == "limit" and rows[-1]["loud"] == 0.0, "low limit at 0: %s %s" % (why, rows))
check(rls.clamp(-5) == 0.0 and rls.clamp(500) == 200.0, "clamp fn")

# Not reached: the verdict says so.
text, best = rls.verdict(rows, why, -13.0, {"crest400": 9.6, "lra": 3.4})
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

# Engine guards on a fake MCP client: no engine, no write on refusal.
class Fake:
    def __init__(self, sid, params):
        self.sid, self.params, self.calls = sid, params, []

    def call(self, name, args=None):
        self.calls.append((name, args))
        if name == "session.info":
            return {"session_id": self.sid}
        return {"params": self.params}


import json, os, tempfile
d = tempfile.mkdtemp()
with open(os.path.join(d, "x.sonora"), "w") as f:
    json.dump({"session_id": "S1"}, f)
ok = Fake("S1", [{"id": "loud", "value": 40.0}])
check(rls.verify(ok, d, "ins:master/3") == 40.0, "verify returns the original loud")
for fake_c, ins, what in ((Fake("S2", [{"id": "loud"}]), "ins:master/3", "other session"),
                          (Fake(None, [{"id": "loud"}]), "ins:master/3", "unverifiable"),
                          (Fake("S1", [{"id": "loud"}]), "ins:12/2", "track insert id"),
                          (Fake("S1", [{"id": "glue"}]), "ins:master/3", "no loud param")):
    try:
        rls.verify(fake_c, d, ins)
        check(False, "refuses: " + what)
    except rls.RackError:
        pass
    check(all(c[0] != "insert.set_params" for c in fake_c.calls), "nothing written: " + what)
rls.set_loud(ok, "ins:master/3", 87.123456)
check(ok.calls[-1] == ("insert.set_params", {"insert": "ins:master/3", "params": [{"id": "loud", "value": 87.123}],
                                              "reason": "rack-loud-solve trial"}), "set payload")
check(rls.parse_measure('{"loudness":{"integrated_lufs":-9.5,"crest400_db":8.0,"lra_lu":3.0}}')["lufs"] == -9.5, "parse")
print("ok")
