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
        self.commit_fails = False

    def commit(self):
        self.calls.append(("agent.commit", None))
        if self.commit_fails:
            raise rls.RackError("agent.commit refused")

    def call(self, name, args=None):
        self.calls.append((name, args))
        if name == "session.info":
            return {"ok": True, "data": {"session_id": self.sid}}
        if name == "mixer.read":
            return {"ok": True, "data": {"items": [
                {"id": "bus:9", "output": "master"}, {"id": "bus:8", "output": "bus:9"}, {"id": "bus:7"}], "next_offset": None}}
        strip = "bus:8" if (args or {}).get("insert") == "ins:8/0" else "bus:9"
        plugin = "urn:sonora:native:finisher"
        return {"ok": True, "data": {"params": self.params, "plugin": {"id": plugin}, "strip": strip}}


import json, os, tempfile
d = tempfile.mkdtemp()
with open(os.path.join(d, "x.sonora"), "w") as f:
    json.dump({"session_id": "S1"}, f)
ok = Fake("S1", [{"key": "loud", "value": 40.0}])
check(rls.verify(ok, d, "ins:9/0") == 40.0, "verify returns the original loud")
for fake_c, ins, what in ((Fake("S2", [{"key": "loud"}]), "ins:9/0", "other session"),
                          (Fake(None, [{"key": "loud"}]), "ins:9/0", "unverifiable"),
                          (Fake("S1", [{"key": "loud"}]), "ins:8/0", "a group bus insert"),
                          (Fake("S1", None), "ins:9/0", "no params listed at all")):
    try:
        rls.verify(fake_c, d, ins)
        check(False, "refuses: " + what)
    except rls.RackError:
        pass
    check(all(c[0] != "insert.set_params" for c in fake_c.calls), "nothing written: " + what)
check(rls.verify(Fake("S1", [{"key": "glue", "value": 3}]), d, "ins:9/0") == 0.0,
      "loud absent: descriptor default 0")
check(rls.find_loud({"params": [{"id": "loud", "value": 7}]}) == 7.0, "id fallback")
rls.set_loud(ok, "ins:9/0", 87.123456)
check(any(c[0] == "mixer.read" for c in ok.calls), "master identified through mixer.read")
check(ok.calls[-1] == ("insert.set_params", {"insert": "ins:9/0", "params": [{"id": "loud", "value": 87.123}],
                                              "reason": "rack-loud-solve trial"}), "set payload")
# The real client: MCP names use '_', the job begins on connect, the Fake never saw that.
import subprocess
sent = []
class FakeProc:
    def __init__(self, *a, **k):
        self.stdin = self; self.stdout = self; self.buf = []
    def write(self, line):
        m = json.loads(line); sent.append(m)
        if "id" in m:
            self.buf.append(json.dumps({"jsonrpc": "2.0", "id": m["id"], "result": {"content": [{"text": "{\"ok\": true}"}]}}) + "\n")
    def flush(self): pass
    def readline(self): return self.buf.pop(0)
    def close(self): pass
    def wait(self, timeout=None): pass
    def kill(self): pass
real_popen, rls.subprocess.Popen = rls.subprocess.Popen, FakeProc
rls.MIN_CALL_GAP = 0
cl = rls.AgentClient(["x"], {})
cl.call("insert.set_params", {})
cl.commit()
rls.subprocess.Popen = real_popen
names = [m["params"]["name"] for m in sent if m.get("method") == "tools/call"]
check(names == ["agent_begin", "insert_set_params", "agent_commit"], "underscore names, begin on connect: %s" % names)

# main() driven end to end with a fake client and stubbed bounce/measure.
import io, contextlib


def drive(measures, commit_fails=False):
    fake = Fake("S1", [{"key": "loud", "value": 40.0}])
    fake.commit_fails = commit_fails
    fake.close = lambda: None
    seq = list(measures)

    def measure(_analyze, _path):
        m = seq.pop(0)
        if isinstance(m, Exception):
            raise m
        return {"lufs": m, "crest400": 8.0, "lra": 3.0}

    saved = (rls.AgentClient, rls.bounce_to, rls.measure_file)
    rls.AgentClient = lambda cmd, env: fake
    rls.bounce_to = lambda agent, folder, name: "x.wav"
    rls.measure_file = measure
    os.environ["SONORA_AGENT_TOKEN"] = "t" * 40
    out, err = io.StringIO(), io.StringIO()
    try:
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = rls.main([d, "--endpoint", "e", "--master-insert", "ins:9/0", "--target-lufs", "-10",
                           "--targets", os.path.join(d, "none.json")])
    finally:
        rls.AgentClient, rls.bounce_to, rls.measure_file = saved
    return rc, fake.calls, err.getvalue()


def sets_then_commit(calls, value):
    names = [(c[0], (c[1] or {}).get("params", [{}])[0].get("value") if c[0] == "insert.set_params" else None)
             for c in calls]
    for i, n in enumerate(names[:-1]):
        if n == ("insert.set_params", value) and names[i + 1][0] == "agent.commit":
            return True
    return False


# (1) trials at the built loud 40 -> -14 (below target: loud branch), 173.333 -> -9.0, 146.7 -> -8.0:
# the best (173.333) is not the last trial.
rc, calls, err = drive([-14.0, -9.0, -8.0])
check(rc == 3, "decreasing stops with exit 3: %s" % rc)
check(sets_then_commit(calls, 173.333), "best write (173.333 pct) is followed by a commit: %s" % calls)
check(calls[-1][0] == "agent.commit", "the run ends on a commit")
# (2) the solve fails after a write: the original loud (40) is written back and committed, then 'restored'.
rc, calls, err = drive([rls.RackError("measure failed")])
check(rc == 1 and sets_then_commit(calls, 40.0), "restore write followed by commit: %s" % calls)
check("restored loud 40.0" in err, "restored is printed: " + err)
# (3) the restore commit is refused: exit 1, 'could not restore', never 'restored'.
rc, calls, err = drive([rls.RackError("measure failed")], commit_fails=True)
check(rc == 1 and "could not restore loud" in err and "restored loud" not in err.replace("could not restore", ""),
      "refused restore commit reported: " + err)

# is_master_bus with the engine's values: "master" is Main, "bus:N" a group bus, no output is refused.
check(rls.is_master_bus(Fake("S1", []), "bus:9") and not rls.is_master_bus(Fake("S1", []), "bus:8")
      and not rls.is_master_bus(Fake("S1", []), "bus:7"), "only the Main bus; no output field refused")
check(rls.parse_measure('{"loudness":{"integrated_lufs":-9.5,"crest400_db":8.0,"lra_lu":3.0}}')["lufs"] == -9.5, "parse")

# Bounce file logic on a temp dir: placeholder, _02, never appearing.
import struct
bd = os.path.join(d, "Bounced Files")
os.makedirs(bd)


def wav(path, frames=100, cut=0):
    data = b"\0" * (frames * 8)
    blob = b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 2, 48000, 384000, 8, 32) \
        + b"data" + struct.pack("<I", len(data)) + data
    with open(path, "wb") as f:
        f.write(blob[:len(blob) - cut])


ph = os.path.join(bd, "t_1_01.wav")
open(ph, "wb").close()
polls = []


def fake_sleep(_):
    polls.append(1)
    if len(polls) == 2:
        wav(ph)  # the sink finishes the render


got = rls.wait_for_bounce(d, "t_1", polls=20, sleep=fake_sleep)
check(got == ph and len(polls) >= 3, "placeholder 0 bytes then final: %s %d" % (got, len(polls)))
before = set(rls.bounce_candidates(d, "t_1"))
wav(os.path.join(bd, "t_1_02.wav"))
check(rls.wait_for_bounce(d, "t_1", before=before, polls=5, sleep=lambda _: None).endswith("t_1_02.wav"), "_02")
check(rls.bounce_candidates(d, "t_1x") == [], "other names do not match")
wav(os.path.join(bd, "t_3_01.wav"), cut=40)  # truncated: never complete
for name in ("t_3", "t_never"):
    try:
        rls.wait_for_bounce(d, name, polls=4, sleep=lambda _: None)
        check(False, "loud error: " + name)
    except rls.RackError:
        pass

# ---- plan 11e: tilt once, then trim (above target) or loud (below) ----
import rack_tilt as rt
# Sign and rounding: rack stronger (e > 0) -> negative tilt (darker); g = -e/0.8, tilt = round(g/0.06).
t, g, sat = rt.tilt_for(2.4)
check(t == -50 and near(g, -3.0) and not sat, "tilt for +2.4 dB: %s %s" % (t, g))
check(rt.tilt_for(-2.4)[0] == 50, "tilt sign: rack too dark -> positive")
check(rt.tilt_for(0.05)[0] == -1 and rt.tilt_for(0.0)[0] == 0, "rounding to whole percent")
t, g, sat = rt.tilt_for(10.0)
check(t == -100 and near(g, -6.0) and sat, "clamp at -6 dB / -100 %%, saturated: %s %s" % (t, sat))
t, g, sat = rt.tilt_for(-9.0)
check(t == 100 and near(g, 6.0) and sat, "clamp at +6 dB / +100 %")
rack_b = [(1000.0, 5.0), (4000.0, 9.0), (5000.0, 3.0), (10000.0, 1.0), (14000.0, 2.0), (16000.0, 9.0)]
targ_b = [(1000.0, 5.0), (4000.0, 0.0), (5000.0, 1.0), (10000.0, -1.0), (14100.0, 0.0), (16000.0, 0.0)]
e, n = rt.high_excess(rack_b, targ_b)
check(n == 3 and near(e, 2.0), "mean of rack minus target over 4.5-14.5 kHz only: %s %s" % (e, n))
check(rt.high_excess(rack_b, [(100.0, 0.0)]) == (None, 0), "no matching band: no value")
check(rt.no_ceiling(False, 0.0, -10, 0.0) and not rt.no_ceiling(True, 0.0, -10, 0.0)
      and rt.no_ceiling(False, 2.0, 0, 50.0) and not rt.no_ceiling(False, 0.0, -10, 20.0)
      and not rt.no_ceiling(False, -3.0, 0, 0.0), "no-ceiling rule")

hand_path = os.path.join(d, "HAND-BOUNCE-NEVER-READ.wav")
spec_path = os.path.join(d, "target-spectrum.json")
CENTERS = [5000.0, 8000.0, 11000.0, 14000.0]
with open(spec_path, "w") as f:
    json.dump({"bands": [{"center_hz": c, "level_db": -20.0} for c in CENTERS]}, f)


def meas(lufs, excess):
    return {"lufs": lufs, "crest400": 8.0, "lra": 3.0, "bands": [(c, -20.0 + excess) for c in CENTERS]}


def drive2(measures, params, spectrum=True):
    fake = Fake("S1", params)
    fake.close = lambda: None
    seq, seen = list(measures), []

    def measure(_analyze, path):
        seen.append(path)
        m = seq.pop(0)
        if isinstance(m, Exception):
            raise m
        return m

    saved = (rls.AgentClient, rls.bounce_to, rls.measure_file)
    rls.AgentClient = lambda cmd, env: fake
    rls.bounce_to = lambda agent, folder, name: "bounce.wav"
    rls.measure_file = measure
    os.environ["SONORA_AGENT_TOKEN"] = "t" * 40
    out, err = io.StringIO(), io.StringIO()
    try:
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = rls.main([d, "--endpoint", "e", "--master-insert", "ins:9/0", "--target-lufs", "-10",
                           "--targets", os.path.join(d, "none.json"), *(["--spectrum-target", spec_path] if spectrum else [])])
    finally:
        rls.AgentClient, rls.bounce_to, rls.measure_file = saved
    writes = [(c[1]["params"][0]["id"], c[1]["params"][0]["value"]) for c in fake.calls if c[0] == "insert.set_params"]
    return rc, writes, out.getvalue(), err.getvalue(), seen


P0 = [{"key": "loud", "value": 0.0}, {"key": "guard", "value": 0.0}]
# Above target: excess +2.4 -> tilt -50 written once; re-bounce excess +0.4 (residual printed, no
# second tilt); LUFS -7.5 is above -10 -> trim by the secant on trim (1 LU/dB): -2.5 -> -10.0.
rc, writes, out, err, seen = drive2([meas(-7.0, 2.4), meas(-7.5, 0.4), meas(-10.0, 0.4)], P0)
check(rc == 0, "converged: %s %s" % (rc, err))
check(writes == [("tilt", -50.0), ("trim", -2.5)], "tilt once then trim only; loud held: %s" % writes)
check("residual excess after the one tilt step: +0.40 dB" in out and "0.8 mean shelf response is an assumption" in out, out)
check("no true-peak ceiling active" in out and "tilt -50 %, trim -2.5 dB, loud 0.0 %" in out, "ceiling + set values: " + out)
check(seen == ["bounce.wav"] * 3 and hand_path not in seen, "only the rack's own bounces were measured")
check(sum(1 for w in writes if w[0] == "tilt") == 1, "tilt written exactly once")
# Below target: loud branch (trim never written); excess within a hair: tilt 0 writes nothing.
rc, writes, out, err, _ = drive2([meas(-12.0, 0.0), meas(-9.9, 0.0)], P0)
check(rc == 0 and [w[0] for w in writes] == ["loud"] and writes[0][1] > 0, "below target solves loud: %s %s" % (writes, err))
check("trim +0.0 dB" in out and "tilt +0 %" in out and "tilt not set" not in out, "values listed: " + out)
# Already inside the stop width after tilt: nothing but the tilt is written.
rc, writes, out, err, _ = drive2([meas(-7.0, 2.4), meas(-10.1, 0.0)], P0)
check(rc == 0 and writes == [("tilt", -50.0)], "inside the stop width after tilt: %s" % writes)
# Saturation names the role balance; guard on (the descriptor default) prints no 'no ceiling'.
rc, writes, out, err, _ = drive2([meas(-10.0, 9.0), meas(-10.0, 4.0)], [{"key": "loud", "value": 0.0}])
check(writes == [("tilt", -100.0)] and "the residual is the role balance, not the Master" in out, out)
check("no true-peak ceiling active" not in out, "guard on: no such line")
# Trim bottoms out: the report says the target is still above.
rc, writes, out, err, _ = drive2([meas(5.0, 0.0), meas(2.0, 0.0), meas(2.0, 0.0), meas(2.0, 0.0)], P0)
check(rc == 3 and "still above at trim -12 dB" in out, "trim limit reported: %s %s" % (rc, out))
# Without --spectrum-target tilt stays 0 and the report says why.
rc, writes, out, err, _ = drive2([meas(-12.0, 3.0), meas(-10.0, 3.0)], P0, spectrum=False)
check(rc == 0 and all(w[0] != "tilt" for w in writes) and "tilt not set (0): no --spectrum-target" in out, out)
saved_spec = spec_path
spec_path = os.path.join(d, "missing.json")
rc, writes, out, err, _ = drive2([], P0)
check(rc == 2 and writes == [], "an unreadable spectrum target is a usage error before any write")
# An original tilt or trim is restored after a failure.
spec_path = saved_spec
rc, writes, out, err, _ = drive2([meas(-7.0, 2.4), rls.RackError("measure failed")],
                                 P0 + [{"key": "tilt", "value": 30.0}, {"key": "trim", "value": -1.0}])
check(rc == 1 and ("tilt", 30.0) in writes and ("trim", -1.0) in writes and writes[-1] == ("loud", 0.0), "restored: %s" % writes)
print("ok")
