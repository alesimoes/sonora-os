#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Closed-loop per-role level balance of a generated rack session (plan
finisher.role_rack section 11f): render one stem per role and the mix, set each
role's strip faders so its level re mix lands on the target of
tools/rack-role-level-targets.json, spread-correct once, then restore the level.

  rack-role-levels.py SESSION_DIR --endpoint PATH --roles ROLES.json --out gains.json
                      [--gains-file prev.json] [--domain nomain|main] [--window START END]
                      [--no-learn-ok] [--main-was-bypassed] [--confirm-level]
                      [--schemas DIR] [--agent sonora-agent-tools] [--analyze sonora-analyze]

Transport and driving rules are those of rack-loud-solve.py (MCP stdio through
sonora-agent-tools, token in SONORA_AGENT_TOKEN, no default endpoint, the
loaded session must be SESSION_DIR's). Needs the Full agent profile.

The Main Finisher is bypassed by a COMMITTED job for the measurement (render.subset
plays the live document, so a staged bypass is not heard) and restored in a
finally, also on SIGINT and SIGTERM; a SIGKILL cannot be caught, so the next run
refuses while a Main insert is bypassed (--main-was-bypassed overrides). Faders are
written absolute through strip.set and stay: this is the balance, not a trial.
The tool refuses any session whose name does not start with `rack-`.

Exit codes: 0 every scored role within +-1 LU and |M| <= 1; 1 error or refusal;
2 usage; 3 not within (table printed, gains file written, strips committed).
"""
import argparse
import functools
import importlib.util
import json
import os
import signal
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # -I drops the script dir; the rack_* modules live beside this tool
import rack_levels as core  # noqa: E402
import rack_levels_engine as eng  # noqa: E402
from rack_gain import GainsError, load_json, validate_gains  # noqa: E402

INTENT = "rack-role-levels: per-role level balance of the rack session"
DATA = os.path.join(HERE, "..", "plugins", "native", "finisher", "data")


class Interrupted(BaseException):
    """A signal: not an Exception, so no `except Exception` on the way swallows it."""


@functools.lru_cache(maxsize=None)
def load_loud_solve():
    spec = importlib.util.spec_from_file_location("rack_loud_solve", os.path.join(HERE, "rack-loud-solve.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def make_client_class(ls):
    class LevelsClient(ls.AgentClient):
        """rack-loud-solve's client with its own intent and a job flag; the base
        __init__ calls begin(), so the class attribute is the initial state."""
        job_open = False

        def begin(self):
            self.call("agent.begin", {"intent": INTENT, "mode": "auto", "job": "general"})
            self.job_open = True

        def commit(self, summary="rack-role-levels"):
            self.call("agent.commit", {"summary": summary})
            self.job_open = False

        def rollback(self):
            self.call("agent.rollback")
            self.job_open = False
    return LevelsClient


def role_groups(listing, roles_path, data_dir):
    """{role: [track ids]} from the roles file (track name -> role; an alias is
    a name for a role, as in the builder; null and 'skip' leave a track out)."""
    alias = {}
    ap = os.path.join(data_dir, "roles_default.json")
    if os.path.exists(ap):
        alias = load_json(ap).get("aliases", {})
    by_name = {}
    for t in listing.tracks:
        by_name.setdefault(t["name"], []).append(t["id"])
    groups = {}
    for name, role in sorted(load_json(roles_path).items()):
        if role in (None, "skip"):
            continue
        if name not in by_name:
            raise core.LevelsError("the roles file names a strip '%s' that is not in the session" % name)
        groups.setdefault(alias.get(role, role), []).extend(by_name[name])
    return groups


def load_prev(path):
    if not path:
        return None
    try:
        doc = load_json(path)
        validate_gains(doc.get("gains_db", {}))
        float(doc["l_mix0"])
        doc.setdefault("c", 0.0)
    except (OSError, ValueError, KeyError, TypeError, GainsError, AttributeError) as e:
        raise core.LevelsError("cannot use --gains-file %s: %s" % (path, e))
    return doc


def write_new(path, doc):
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o644)
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=2)
        f.write("\n")


class Run:
    """One run's state; `restore_state` is what a failed restore must report."""

    def __init__(self, a, agent, ls, measure, sleep):
        self.a, self.agent, self.ls, self.measure, self.sleep = a, agent, ls, measure, sleep
        self.recorded, self.armed, self.written = {}, False, {}

    def env(self, listing):
        a = self.a
        render = lambda strips, s, e: eng.render(self.agent, a.session, strips, s, e, self.ls.wav_complete,
                                                 self.ls.bounce_candidates, self.sleep)
        return core.Env(render, self.measure, lambda: listing.faders(),
                        lambda values, why: eng.write_faders(self.agent, values, why, self.written),
                        [t["id"] for t in listing.tracks])

    def measure_session(self, listing, groups, targets, prev):
        a = self.a
        env = self.env(listing)
        if a.domain == "nomain":
            self.recorded = {i["id"]: i["bypass"] for i in listing.main_inserts}
            self.armed = True  # before the write: a commit that succeeds and a read back that fails still needs the restore
            eng.set_bypass(self.agent, sorted(self.recorded), {i: True for i in self.recorded}, "rack-role-levels: Main bypass")
        return core.solve(env, groups, targets, a.domain, a.window, prev, confirm_level=a.confirm_level), env

    def prepare(self, sid, targets, prev):
        eng.check_session(self.agent, sid)
        listing = eng.Listing(eng.read_all_strips(self.agent))
        eng.check_main(listing, self.a.main_was_bypassed)
        groups = role_groups(listing, self.a.roles, self.a.data)
        if not listing.tracks:
            raise core.LevelsError("the session has no track")
        eng.probe_full_profile(self.agent, listing.tracks[0]["id"])
        eng.check_learn(self.agent, listing, self.a.no_learn_ok)
        return listing, groups

    def restore(self):
        """Signals are ignored while the restore runs; returns (ids still wrong, why)."""
        old = {s: signal.signal(s, signal.SIG_IGN) for s in (signal.SIGINT, signal.SIGTERM)}
        try:
            if self.armed:
                return eng.restore(self.agent, self.recorded)
            if self.agent.job_open:  # a refusal before any write still closes its job
                try:
                    self.agent.rollback()
                except Exception:
                    pass
            return [], ""
        finally:
            for s, h in old.items():
                signal.signal(s, h)


def left_on_report(run, ids, why):
    lines = ["MAIN BYPASS LEFT ON: " + ", ".join(ids), "restore failed: " + why]
    if run.written:
        lines.append("faders written so far (strip, dB): " + ", ".join("%s %.2f" % kv for kv in sorted(run.written.items())))
    return "\n".join(lines)


def main_active_levels(run, listing, groups, result, targets):
    """Informational render with the Master active (not scored)."""
    env = run.env(listing)
    scored = {x["role"]: x["strips"] for x in result.rows}
    windows = {x["role"]: x["window"] for x in result.rows}
    _l_mix, levels = core.measure_round(env, scored, result.window, windows)
    return core.info_table(result.rows, levels, targets)


def execute(run, sid, targets, prev):
    """Returns (exit code, result, text, listing, groups); the restore has run."""
    result = listing = groups = err = None
    handlers = {}
    for s in (signal.SIGINT, signal.SIGTERM):
        def on_signal(n, _f, s=s):
            raise Interrupted(signal.Signals(n).name)
        handlers[s] = signal.signal(s, on_signal)
    try:
        listing, groups = run.prepare(sid, targets, prev)
        (result, _env) = run.measure_session(listing, groups, targets, prev)
    except BaseException as e:  # restore first, whatever it was
        err = e
    finally:
        for s, h in handlers.items():
            signal.signal(s, h)
    ids, why = run.restore()
    if ids:
        print(left_on_report(run, ids, why), file=sys.stderr)
        return 1, None, "", listing, groups
    if err is not None:
        if isinstance(err, Interrupted):
            print("interrupted by %s; the Main bypass was restored" % err, file=sys.stderr)
        elif isinstance(err, (core.LevelsError, eng.EngineError, run.ls.RackError, OSError, ValueError, KeyError)):
            print("error: %s" % err, file=sys.stderr)
        else:
            raise err
        return 1, None, "", listing, groups
    return 0, result, "", listing, groups


def finish(run, a, targets, result, listing, groups):
    text = core.report(result)
    if a.domain == "nomain":
        try:
            text += "\n\n" + main_active_levels(run, listing, groups, result, targets)
        except (core.LevelsError, eng.EngineError, run.ls.RackError, OSError) as e:
            text += "\n\nthe informational Main-active render failed: %s" % e
    write_new(a.out, core.gains_file(result, core.targets_sha()))
    print(text)
    print("gains file: %s (build with --gain measured --gains-file; re-run Learn after a rebuild)" % a.out)
    return 0 if result.ok else 3


def parser():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("session", metavar="SESSION_DIR")
    ap.add_argument("--endpoint", required=True, help="the engine's control socket; no default")
    ap.add_argument("--roles", required=True, help="roles.json: track name -> role")
    ap.add_argument("--out", required=True, help="gains file written (never overwritten)")
    ap.add_argument("--gains-file", help="a previous run's gains file: keeps its l_mix0 and c")
    ap.add_argument("--domain", choices=("nomain", "main"), default="nomain")
    ap.add_argument("--window", nargs=2, type=float, default=None, metavar=("START_S", "END_S"),
                    help="default window in SESSION time (not the research clock); default: the targets file's "
                         "window shifted by its clock_offset_s. A role with its own window keeps it")
    ap.add_argument("--no-learn-ok", action="store_true", help="run although every learn_* bias is 0")
    ap.add_argument("--main-was-bypassed", action="store_true",
                    help="a Main insert is bypassed on purpose: run, and restore to bypassed")
    ap.add_argument("--confirm-level", action="store_true", help="one more mix render to measure the final level")
    ap.add_argument("--data", default=DATA, help="finisher data dir (role aliases)")
    ap.add_argument("--schemas", default="/usr/share/sonora/ssp/v1")
    ap.add_argument("--agent", default="sonora-agent-tools")
    ap.add_argument("--analyze", default="sonora-analyze")
    return ap


def main(argv, client_class=None, measure=None, sleep=time.sleep):
    a = parser().parse_args(argv)
    if os.path.exists(a.out):
        print("error: %s exists; not overwritten" % a.out, file=sys.stderr)
        return 2
    ls = load_loud_solve()
    if client_class is None and not os.environ.get("SONORA_AGENT_TOKEN"):
        print("error: SONORA_AGENT_TOKEN is not set", file=sys.stderr)
        return 1
    try:
        sid = ls.session_id_of(a.session)
        prev = load_prev(a.gains_file)
        targets = core.load_targets()
        a.window = tuple(a.window) if a.window else core.default_window(targets)
        agent = (client_class or make_client_class(ls))(
            [a.agent, "--schemas", a.schemas, "--mode", "auto", "--endpoint", a.endpoint], dict(os.environ))
    except (ls.RackError, core.LevelsError, OSError, ValueError) as e:
        print("error: %s" % e, file=sys.stderr)
        return 1
    measure = measure or (lambda p: ls.measure_file(a.analyze, p)["lufs"])
    run = Run(a, agent, ls, measure, sleep)
    try:
        code, result, _t, listing, groups = execute(run, sid, targets, prev)
        return finish(run, a, targets, result, listing, groups) if code == 0 else code
    finally:
        agent.close()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
