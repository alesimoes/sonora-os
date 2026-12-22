# SPDX-License-Identifier: GPL-3.0-or-later
"""The engine side of tools/rack-role-levels.py (plan finisher.role_rack 11f):
what to read from the mixer, the committed Main bypass and its restore, the
committed fader batches, the render and its file. Every function takes the
`agent` (an MCP client with call/begin/commit/rollback and `job_open`), so
tests drive it with a fake engine.

Why every step is its own begin/commit pair: render.subset plays the engine's
LIVE document, never a job's staged copy, so a bypass or a fader that was only
staged is not heard. And a job is never held open across a render or a wait, so
a failure leaves at most one open job, which `restore` rolls back first.
"""
import os

MAIN_PLUGIN = "urn:sonora:native:finisher"
TRACK_PLUGIN = "urn:sonora:native:finisher_track"
LEARN_KEYS = ("learn_sub", "learn_bass", "learn_lowmid", "learn_mid", "learn_pres", "learn_air")
MARKER = "rack-"
PAGE = 100
PROBE_S = 1.0


class EngineError(Exception):
    """A refusal or a failure of the engine side; the CLI exits 1."""


def data_of(reply):
    """The engine wraps a reply in {"ok", "data"}; tolerate both."""
    return reply.get("data", reply) if isinstance(reply, dict) else {}


def step(agent, summary, fn):
    """One begin/commit pair around fn(); the job is open only inside it. An
    exception leaves the job open on purpose: `restore` rolls it back."""
    if not agent.job_open:
        agent.begin()
    out = fn()
    agent.commit(summary)
    return out


def reading(agent, fn):
    """Every tool is refused without a job, reads too: a read is its own pair."""
    return step(agent, "rack-role-levels: read", fn)


def read_all_strips(agent):
    """mixer.read paged to the end (limit 100)."""
    def go():
        items, offset = [], 0
        while offset is not None:
            page = data_of(agent.call("mixer.read", {"offset": offset, "limit": PAGE}))
            items.extend(page.get("items", []))
            offset = page.get("next_offset")
        return items
    return reading(agent, go)


def insert_ref(strip, ins):
    return {"id": ins["id"], "plugin": str((ins.get("plugin") or {}).get("id", "")),
            "bypass": bool(ins.get("bypass", False)), "strip": strip["id"]}


class Listing:
    """The ids the run needs, from one paged mixer.read."""

    def __init__(self, items):
        self.main = None
        self.main_inserts, self.tracks, self.finishers = [], [], []
        mains = [s for s in items if s.get("role") == "bus" and s.get("output") == "master"]
        if len(mains) != 1:
            raise EngineError("expected one Main bus (a bus whose output is the master), found %d" % len(mains))
        self.main = mains[0]["id"]
        for s in items:
            refs = [insert_ref(s, i) for i in s.get("inserts", [])]
            if s["id"] == self.main:
                self.main_inserts = refs
            if s.get("role") == "audio":
                self.tracks.append({"id": s["id"], "name": s.get("name", ""), "gain_db": float(s.get("gain_db", 0.0))})
            self.finishers.extend(r for r in refs if r["plugin"] == TRACK_PLUGIN)

    def faders(self):
        return {t["id"]: t["gain_db"] for t in self.tracks}


def check_session(agent, want_id):
    """Preconditions 0a and 0b (identity and marker); the Main inserts are checked on the listing."""
    info = reading(agent, lambda: data_of(agent.call("session.info")))
    got = info.get("session_id")
    if not got:
        raise EngineError("session.info gave no session_id: cannot verify the loaded session; refusing")
    if got != want_id:
        raise EngineError("the engine holds another session (id %s), not the one in SESSION_DIR; refusing" % got)
    name = str(info.get("name", ""))
    if not name.startswith(MARKER):
        raise EngineError("the loaded session is named '%s': a generated rack session starts with '%s' "
                          "(tools/build-rack-session.py writes it); refusing" % (name, MARKER))


def check_main(listing, main_was_bypassed):
    ins = listing.main_inserts
    if len(ins) != 1 or ins[0]["plugin"] != MAIN_PLUGIN:
        raise EngineError("the Main strip %s must hold only the Finisher (%s); it holds %s: not a generated rack session"
                          % (listing.main, MAIN_PLUGIN, [i["plugin"] for i in ins] or "nothing"))
    already = [i["id"] for i in ins if i["bypass"]]
    if already and not main_was_bypassed:
        raise EngineError("Main insert(s) %s are already bypassed (a killed earlier run?): refusing so the bypass "
                          "does not become permanent; un-bypass them, or pass --main-was-bypassed to restore to bypassed"
                          % ", ".join(already))


def probe_full_profile(agent, strip):
    """render.subset is an agent.command, refused under the Careful profile."""
    try:
        step(agent, "rack-role-levels: profile probe",
             lambda: agent.call("render.subset", {"strips": [strip], "range": {"start_s": 0.0, "end_s": PROBE_S}}))
    except Exception as e:
        if "full profile" in str(e).lower():
            raise EngineError("render.subset needs the Full agent profile (the engine refused it: %s)" % str(e)[:200])
        raise


def learn_state(agent, finishers):
    """Max |learn_*| over every Track Finisher insert, by insert.get (mixer.read
    carries only the first 8 params, which hide the learn_* ones)."""
    def go():
        top = 0.0
        for f in finishers:
            for p in data_of(agent.call("insert.get", {"insert": f["id"]})).get("params", []):
                if p.get("key", p.get("id")) in LEARN_KEYS:
                    top = max(top, abs(float(p.get("value", 0.0))))
        return top
    return reading(agent, go)


def check_learn(agent, listing, no_learn_ok):
    if no_learn_ok:
        return
    if not listing.finishers:
        raise EngineError("the session has no Track Finisher insert")
    if learn_state(agent, listing.finishers) == 0.0:
        raise EngineError("every learn_* bias of every Track Finisher is 0: Learn was not run (or the session was rebuilt "
                          "after it). Run Learn first, or pass --no-learn-ok")


def set_bypass(agent, ids, states, why):
    """ids -> states[id]; one committed job, read back with insert.get."""
    def go():
        for i in ids:
            agent.call("insert.bypass", {"insert": i, "bypass": states[i], "reason": why})
    step(agent, why, go)
    bad = reading(agent, lambda: [i for i in ids if bool(data_of(agent.call("insert.get", {"insert": i}))
                                                         .get("bypass", False)) != states[i]])
    if bad:
        raise EngineError("insert(s) %s did not take the bypass state asked" % ", ".join(bad))


def restore(agent, recorded):
    """Back to the recorded bypass states: roll back an open job first (begin is
    refused while one is open), then one committed job and a read back. Never
    raises; returns the ids still wrong (empty = restored) and the error text."""
    ids = sorted(recorded)
    try:
        if agent.job_open:
            agent.rollback()
    except Exception as e:
        return ids, "rollback: %s" % e
    try:
        set_bypass(agent, ids, recorded, "rack-role-levels: restore Main")
    except Exception as e:
        return ids, str(e)
    return [], ""


def render_path(folder, answer):
    """(path, name, candidates callable) from render.subset's answer: `file`
    relative to the session folder, `render` the name."""
    a = data_of(answer)
    name = str(a.get("render", ""))
    rel = a.get("file") or ("Bounced Files/%s.wav" % name if name else "")
    if not rel:
        raise EngineError("render.subset's answer names no file: %r" % a)
    return os.path.join(folder, rel), name


def wait_for_render(folder, answer, wav_complete, bounce_candidates, polls=600, sleep=None, pause=0.5):
    """The named file, once its size is > 44, equal over two polls and a
    consistent WAV; else the lowest <render>_NN.wav. Bounded by polls."""
    path, name = render_path(folder, answer)
    last = {}
    for _ in range(polls):
        found = [path] if os.path.exists(path) else (bounce_candidates(folder, name) if name else [])
        for p in found[:1]:
            size = os.path.getsize(p)
            if size > 44 and last.get(p) == size and wav_complete(p):
                return p
            last[p] = size
        sleep(pause)
    raise EngineError("the render %s did not appear or finish" % path)


def render(agent, folder, strips, start_s, end_s, wav_complete, bounce_candidates, sleep, polls=600):
    """One render.subset in its own committed job, then the wait with no job open."""
    ans = step(agent, "rack-role-levels: render", lambda: agent.call(
        "render.subset", {"strips": list(strips), "range": {"start_s": float(start_s), "end_s": float(end_s)}}))
    if isinstance(ans, dict) and (ans.get("ok") is False or ans.get("error")):
        raise EngineError("render.subset refused: %s" % str(ans.get("error") or ans)[:300])
    return wait_for_render(folder, ans, wav_complete, bounce_candidates, polls, sleep)


def write_faders(agent, values, why, log):
    """strip.set for every strip in one committed job; `log` keeps what is
    committed, for the report of a failed restore."""
    def go():
        for s in sorted(values):
            try:
                agent.call("strip.set", {"strip": s, "gain_db": float(values[s]), "reason": why})
            except Exception as e:
                raise EngineError("strip.set refused %s = %.2f dB: %s" % (s, values[s], str(e)[:200]))
    step(agent, why, go)
    log.update(values)
