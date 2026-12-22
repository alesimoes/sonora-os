#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Closed-loop fit of the Master Finisher `tilt`, `trim` and `loud` params
(plan finisher.role_rack sections 11d M4 and 11e, ADR-0356 s.16-17): bounce,
measure integrated LUFS / crest400 / LRA with sonora-analyze, then
  1. tilt, ONCE (only with --spectrum-target): the rack's own bounce's mean
     excess over 4.5-14.5 kHz against the target spectrum, g = clamp(-e/0.8,
     -6, 6) dB, tilt = round(g/0.06) %; re-bounce, print the residual, no
     second tilt step (0.8 is an assumed mean shelf response). The hand bounce
     is never read: the target is a spectrum file measured from it earlier.
  2. LUFS, after tilt: above target -> secant on `trim` (dB, -12..0, loud
     held), below -> secant on `loud` (0-200 %, trim 0), starting from the
     built loud; stop within 0.3 LU or after 4 bounces; the best measured
     value stays on the Master insert.
Rack-acceptance.py lists the report lines this adds.

  rack-loud-solve.py SESSION_DIR --endpoint PATH --master-insert ins:master/N
                     [--targets targets.json] [--target-lufs N]
                     [--target-key full_mix.main.all] [--schemas DIR]
                     [--spectrum-target FILE [--spectrum-key a.b]] [--band-tol 1.5]
                     [--agent sonora-agent-tools] [--analyze sonora-analyze]
                     [--dry-run]

Transport: the MCP stdio server `sonora-agent-tools --schemas DIR --mode auto
--endpoint PATH` (the engine's local control socket), token from the env var
SONORA_AGENT_TOKEN. Tools used: session.info (identity check), insert.get
(read the Master insert), insert.set_params (payload {insert, params:[{id,
value}], reason}; outside undo by design) and bounce.mix (mode offline, file
wav; the engine writes `Bounced Files/<name>_NN.wav` in the session folder
(a 0-byte placeholder first)
ASYNCHRONOUSLY, so the tool waits for the file to exist and stop growing, with
a bounded number of polls, before it measures). sonora-ctl has no such calls.

There is NO default endpoint: the owner's running engine is never targeted by
accident. The tool refuses unless session.info's session_id equals the
session_id in the .sonora file of SESSION_DIR (the engine reports no folder
path; the id is what identifies the loaded session), and if that cannot be
verified it refuses. It also refuses an insert that is not on the master
(ins:<main bus>/<slot>) or that has no `loud` param (a Track insert), and writes
nothing then. The original `loud` is restored if the solve fails after a write. A `loud`
absent from insert.get (stored overrides only) reads as the descriptor default
0 %; the param shape ({key, value}) and the bounce file naming are G4 live checks.

The target is the acceptance target of the targets json (key "I"), never a
value taken from the owner's bounce. A LUFS fit on one programme is not an
acceptance: the report never says "within tolerance"; it lists crest400 and
LRA against plan 0b (+-1.0 dB, +-1.0 LU) and says a second programme
(per-role stems) is still needed.

Exit codes: 0 converged on the LUFS target, 1 error (engine, tool, refusal;
the original `loud` restored), 2 no target LUFS / usage, 3 not converged
(flat, decreasing, limit or 4 bounces; the best measured value is left).
"""
import argparse
import json
import os
import re
import subprocess
import time
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # python -I does not; rack_tilt.py sits next to this file
import rack_tilt  # noqa: E402
from rack_bounce import RackError, wav_complete, bounce_candidates, wait_for_bounce  # noqa: E402,F401
LOUD_DEFAULT = 0.0  # descriptor default of the Master `loud` (not 100)
LOUD_MIN, LOUD_MAX, LOUD_START = 0.0, 200.0, 100.0
TRIM_MIN, TRIM_MAX = -12.0, 0.0  # the solve only goes down with Trim; up is `loud`
TRIM_SLOPE = 1.0     # LU per dB: a gain stage after the last level measure
LUFS_TOL = 0.3       # LU, stop rule
MAX_ITER = 4         # bounces, the warm-up not counted
ASSUMED_SLOPE = 0.03  # LU per % until two points exist (plan 11d test 1: +1.5 LU at 100 %)
MIN_CALL_GAP = 0.06  # s: under the engine's 20 tool calls a second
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


def load_target(path, key):
    with open(path, "r", encoding="utf-8") as f:
        node = json.load(f)
    for part in key.split("."):
        node = node[part]
    return node


def parse_measure(text):
    doc = json.loads(text)
    ld = doc["loudness"]
    m = {"lufs": float(ld["integrated_lufs"]), "crest400": float(ld["crest400_db"]), "lra": float(ld["lra_lu"])}
    if doc.get("bands"):
        m["bands"] = rack_tilt.bands_of(doc)
    return m


class AgentClient:
    """Minimal MCP stdio client for sonora-agent-tools (JSON-RPC, one message
    per line)."""

    def __init__(self, cmd, env):
        self.p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL, text=True, env=env)
        self.n = 0
        self.last_call = 0.0
        try:
            self._rpc("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                     "clientInfo": {"name": "rack-loud-solve", "version": "1"}})
            self._send({"jsonrpc": "2.0", "method": "notifications/initialized"})
            self.begin()
        except BaseException:
            self.close()  # no orphaned sonora-agent-tools child
            raise

    def begin(self):
        # Writes stage on an agent job's copy; without a job every tool is refused.
        self.call("agent.begin", {"intent": "rack-loud-solve: loud trials on the Master Finisher",
                                  "mode": "auto", "job": "general"})

    def commit(self):
        self.call("agent.commit", {"summary": "rack-loud-solve: loud"})

    def checkpoint(self):
        """Apply the staged writes to the live mix (bounce.mix plays the live
        mix, not the job's copy), then open the next job."""
        self.commit()
        self.begin()

    def _send(self, msg):
        self.p.stdin.write(json.dumps(msg) + "\n")
        self.p.stdin.flush()

    def _rpc(self, method, params):
        self.n += 1
        self._send({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params})
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise RackError("sonora-agent-tools closed the pipe")
            r = json.loads(line)
            if r.get("id") == self.n:
                if "error" in r:
                    raise RackError("%s: %s" % (method, r["error"]))
                return r.get("result") or {}

    def call(self, name, args=None):
        # The engine allows 20 tool calls a second per job.
        wait = MIN_CALL_GAP - (time.monotonic() - self.last_call)
        if wait > 0:
            time.sleep(wait)
        self.last_call = time.monotonic()
        # The MCP tool name is the ssp id with '.' replaced by '_' (ssp README).
        r = self._rpc("tools/call", {"name": name.replace(".", "_"), "arguments": args or {}})
        text = "".join(c.get("text", "") for c in r.get("content", []))
        if r.get("isError"):
            raise RackError("%s refused: %s" % (name, text[:300]))
        try:
            return json.loads(text)
        except ValueError:
            return {"text": text}

    def close(self):
        try:
            self.p.stdin.close()
            self.p.wait(timeout=5)
        except (OSError, subprocess.TimeoutExpired):
            self.p.kill()


def session_id_of(folder):
    names = sorted(f for f in os.listdir(folder) if f.endswith(".sonora"))
    if len(names) != 1:
        raise RackError("expected one .sonora in %s, found %d" % (folder, len(names)))
    with open(os.path.join(folder, names[0]), "r", encoding="utf-8") as f:
        sid = json.load(f).get("session_id")
    if not sid:
        raise RackError("no session_id in %s: the loaded session cannot be verified" % names[0])
    return sid


def find_loud(insert):
    """The session file writes params as {"key", "value"} (`id` accepted as a
    fallback). The model stores overrides only, so a `loud` still at its
    default is absent from the list: for a Finisher on the master that means
    the descriptor default, 0 % (param_tables.cpp). G4 live check."""
    params = insert.get("params")
    if params is None:
        return None
    for p in params:
        if p.get("key", p.get("id")) == "loud":
            return float(p.get("value", 0.0))
    plugin = insert.get("plugin") or {}
    if "finisher" in str(plugin.get("id", "")).lower():
        return LOUD_DEFAULT
    return None


def is_master_bus(agent, strip):
    """The Main bus is the strip mixer.read gives output "master" (the group
    buses and the room return say "bus:N"). A strip with no output field is not
    accepted. Read from mixer.read, paged."""
    if not strip.startswith("bus:"):
        return False
    offset = 0
    while offset is not None:
        page = agent.call("mixer.read", {"offset": offset})
        data = page.get("data", page)
        for item in data.get("items", []):
            if item.get("id") == strip:
                return item.get("output") == "master"
        offset = data.get("next_offset")
    return False


def find_param(insert, key, default):
    """A param as stored (overrides only), else the descriptor default."""
    for p in insert.get("params") or []:
        if p.get("key", p.get("id")) == key:
            return float(p.get("value", default))
    return default


def verify(agent, folder, insert_id):
    """The original loud; see verify_all."""
    return verify_all(agent, folder, insert_id)["loud"]


def verify_all(agent, folder, insert_id):
    """Refuse unless the engine holds SESSION_DIR's session and the insert is
    a master insert with a `loud` param. Returns the original loud, trim,
    tilt and guard (descriptor defaults 0, 0, 0 and on when not stored)."""
    want = session_id_of(folder)
    info = agent.call("session.info")
    got = info.get("session_id") or (info.get("data") or {}).get("session_id")
    if not got:
        raise RackError("session.info gave no session_id: cannot verify the loaded session; refusing")
    if got != want:
        raise RackError("the engine holds another session (id %s), not %s; refusing" % (got, folder))
    ins = agent.call("insert.get", {"insert": insert_id})
    ins = ins.get("data", ins)  # the engine wraps the reply in {"ok", "data"}
    plugin_id = str((ins.get("plugin") or {}).get("id", ""))
    on_master = (plugin_id.endswith(":finisher")
                 and (insert_id.startswith("ins:master/") or is_master_bus(agent, str(ins.get("strip", "")))))
    if not on_master:
        raise RackError("%s is not the Master Finisher (urn:sonora:native:finisher); refusing" % insert_id)
    loud = find_loud(ins)
    if loud is None:
        raise RackError("%s is not a Finisher with a `loud` param (a Track insert?); nothing written" % insert_id)
    return {"loud": loud, "trim": find_param(ins, "trim", 0.0), "tilt": find_param(ins, "tilt", 0.0),
            "guard": find_param(ins, "guard", 1.0) >= 0.5}


def set_param(agent, insert_id, key, value, why="rack-loud-solve trial"):
    """`loud` and `tilt` are percent, `trim` is dB: the plugin's own units."""
    agent.call("insert.set_params", {"insert": insert_id, "params": [{"id": key, "value": round(value, 3)}],
                                     "reason": why})


def set_loud(agent, insert_id, loud, why="rack-loud-solve trial"):
    set_param(agent, insert_id, "loud", loud, why)


def bounce_to(agent, folder, name):
    before = set(bounce_candidates(folder, name))
    getattr(agent, "checkpoint", lambda: None)()
    r = agent.call("bounce.mix", {"mode": "offline", "file": "wav", "name": name, "reason": "rack-loud-solve trial"})
    if r.get("ok") is False or r.get("error"):
        raise RackError("bounce.mix refused: %s" % (r.get("error") or r)[:300])
    return wait_for_bounce(folder, name, before)


def measure_file(analyze, path):
    p = subprocess.run([analyze, "measure", path], capture_output=True)
    if p.returncode != 0:
        raise RackError("sonora-analyze measure failed (%d): %s" % (p.returncode, p.stderr.decode(errors="replace")[:300]))
    return parse_measure(p.stdout.decode())


def fit(agent, a, orig, target, ref, spectrum, written):
    """Plan 11e item 3: tilt once, then the integrated-LUFS solve on `trim`
    (bounce above target) or `loud` (below). Returns (rows, reason, key, state,
    notes). `written` collects the params touched, for the restore."""
    tag = "loudsolve_%d" % os.getpid()
    count = [0]
    state = {"tilt": 0.0, "trim": 0.0, "loud": orig["loud"]}
    notes = []

    def put(key, value, why="rack-loud-solve trial"):
        written.add(key)
        set_param(agent, a.master_insert, key, value, why)
        state[key] = value

    def bounce_measure():
        count[0] += 1
        return measure_file(a.analyze, bounce_to(agent, a.session, "%s_%d" % (tag, count[0])))

    bounce_to(agent, a.session, tag + "_warmup")  # the first bounce after a load can be nearly silent
    for key in ("tilt", "trim"):  # step 1 starts from tilt 0 and trim 0
        if orig[key] != 0.0:
            put(key, 0.0, "rack-loud-solve: start")
    seed = bounce_measure()
    if spectrum is None:
        notes.append("tilt not set (0): no --spectrum-target; the targets json holds no master spectrum")
    else:
        e0, _ = rack_tilt.high_excess(seed.get("bands", []), spectrum)
        if e0 is None:
            notes.append("tilt not set (0): no 4.5-14.5 kHz band of the bounce matches the target spectrum")
        else:
            tilt, gain, saturated = rack_tilt.tilt_for(e0)
            e1 = None
            if tilt != 0:
                put("tilt", float(tilt), "rack-loud-solve: tilt, one shot")
                seed = bounce_measure()
                e1, _ = rack_tilt.high_excess(seed.get("bands", []), spectrum)
            notes += rack_tilt.tilt_lines(a.spectrum_target, e0, tilt, gain, saturated, e1, a.band_tol)
    fixed = {"tilt": state["tilt"]}
    if seed["lufs"] > target + LUFS_TOL:
        key, lo, hi, slope0, start = "trim", TRIM_MIN, TRIM_MAX, TRIM_SLOPE, 0.0
        fixed["loud"] = state["loud"]
    else:
        key, lo, hi, slope0, start = "loud", LOUD_MIN, LOUD_MAX, ASSUMED_SLOPE, state["loud"]
        fixed["trim"] = 0.0

    def measure_at(x):
        put(key, x)
        return bounce_measure()

    rows, reason = solve(measure_at, target, start, key, lo, hi, slope0, seed, fixed)
    return rows, reason, key, state, notes


def final_lines(state, guard_on):
    out = ["fitted to this one programme: tilt %+.0f %%, trim %+.1f dB, loud %.1f %%"
           % (state["tilt"], state["trim"], state["loud"])]
    if rack_tilt.no_ceiling(guard_on, state["trim"], state["tilt"], state["loud"]):
        out.append("no true-peak ceiling active (guard off and trim > 0 or tilt != 0 with loud 0): "
                   "no true-peak figure is a limit here")
    return out


def restore(agent, insert_id, original, written):
    """Original values back (loud last, always: it is the one every run may
    have touched), then one commit; says what could not be restored."""
    keys = sorted(written - {"loud"}) + ["loud"]
    units = {"loud": "%", "tilt": "%", "trim": "dB"}
    try:
        for k in keys:
            set_param(agent, insert_id, k, original[k], "rack-loud-solve: restore")
        agent.commit()
        for k in keys:
            print("restored %s %.1f %s" % (k, original[k], units[k]), file=sys.stderr)
    except (RackError, OSError, ValueError) as e:
        print("could not restore loud %.1f %%: %s (the live Master may hold the last trial)"
              % (original["loud"], e), file=sys.stderr)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("session")
    ap.add_argument("--endpoint", required=True, help="the engine's control socket; no default")
    ap.add_argument("--master-insert", required=True, help="the Master Finisher insert id (ins:<main bus>/<slot>, e.g. ins:3764/0, or ins:master/N); refused on any other bus")
    ap.add_argument("--targets", default=os.path.join(HERE, "..", "brain", "research",
                                                      "2026-12-20-role-profiles-from-the-mix.json"))
    ap.add_argument("--target-key", default="full_mix.main.all")
    ap.add_argument("--target-lufs", type=float, help="override the targets json (acceptance target only)")
    ap.add_argument("--schemas", default="/usr/share/sonora/ssp/v1")
    ap.add_argument("--agent", default="sonora-agent-tools")
    ap.add_argument("--analyze", default="sonora-analyze")
    ap.add_argument("--spectrum-target", help="JSON with the target master spectrum as `bands` ([{center_hz, "
                    "level_db}], LUFS-normalised, as `sonora-analyze measure` writes them); without it tilt stays 0")
    ap.add_argument("--spectrum-key", default="", help="dotted path of the node holding `bands` in --spectrum-target")
    ap.add_argument("--band-tol", type=float, default=1.5, help="dB: residual high-band excess above this is reported")
    ap.add_argument("--dry-run", action="store_true", help="print the plan, run nothing")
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
    spectrum = None
    if a.spectrum_target:
        try:
            spectrum = rack_tilt.load_spectrum(a.spectrum_target, a.spectrum_key)
        except (OSError, KeyError, ValueError, TypeError) as e:
            print("error: --spectrum-target: %s" % e, file=sys.stderr)
            return 2
    cmd = [a.agent, "--schemas", a.schemas, "--mode", "auto", "--endpoint", a.endpoint]
    if a.dry_run:
        print("transport: MCP stdio, SONORA_AGENT_TOKEN from the environment: " + " ".join(cmd))
        for step in ("session.info (session_id must equal %s's .sonora)" % a.session,
                     "agent.begin (writes need a job), mixer.read (the insert must sit on the Main bus)",
                     "insert.get {insert: %s} (must have `loud`; tilt, trim, loud and guard read)" % a.master_insert,
                     "bounce.mix {mode: offline, file: wav, name: ...} (warm-up, discarded)",
                     "tilt once (only with --spectrum-target): excess of the bounce's 4.5-14.5 kHz bands vs the target, "
                     "tilt = round(clamp(-e/0.8, -6, 6) / 0.06) %, one insert.set_params, re-bounce, residual printed",
                     "LUFS solve after tilt: above target -> `trim` (dB, -12..0, loud held); below -> `loud` (%, trim 0)",
                     "per trial: insert.set_params {insert, params:[{id: loud|trim, value}]}, agent.commit + agent.begin, bounce.mix, "
                     "wait for Bounced Files/<name>_NN.wav, %s measure FILE" % a.analyze,
                     "end: insert.set_params (best or original), agent.commit"):
            print(step)
        print("target LUFS %.2f; first trial at the built loud, %d bounces max, stop within %.1f LU" % (target, MAX_ITER, LUFS_TOL))
        return 0
    if not os.environ.get("SONORA_AGENT_TOKEN"):
        print("error: SONORA_AGENT_TOKEN is not set", file=sys.stderr)
        return 1
    agent, original, rows, written = None, None, [], set()
    try:
        agent = AgentClient(cmd, dict(os.environ))
        original = verify_all(agent, a.session, a.master_insert)
        rows, reason, key, state, notes = fit(agent, a, original, target, ref, spectrum, written)
        text, best = verdict(rows, reason, target, ref, key)
        if rows[-1][key] != best[key]:
            set_param(agent, a.master_insert, key, best[key], "rack-loud-solve: best measured")
            state[key] = best[key]
        if key == "trim" and best[key] <= TRIM_MIN and best["lufs"] > target + LUFS_TOL:
            notes.append("the target is still above at trim %.0f dB: the Master cannot lower it further" % TRIM_MIN)
        text = "\n".join([text] + notes + final_lines(state, original["guard"]))
        agent.commit()  # the best value must reach the live mix, not stay staged
    except (RackError, OSError, ValueError, KeyError) as e:
        print("error: %s" % e, file=sys.stderr)
        if agent is not None and original is not None:
            restore(agent, a.master_insert, original, written)
        return 1
    finally:
        if agent is not None:
            agent.close()
    print(table(rows))
    print(text)
    return 0 if reason == "converged" else 3


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
