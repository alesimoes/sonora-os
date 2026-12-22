# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/rack-role-levels.py and tools/rack_levels_engine.py against a fake
engine (plan finisher.role_rack 11f tests 8, 10, 11, 13): no real engine, no
sonora-analyze. Usage: test_rack_levels_cli.py RACK_ROLE_LEVELS_PY"""
import contextlib
import importlib.util
import io
import json
import math
import os
import signal
import subprocess
import sys
import tempfile

tool = os.path.abspath(sys.argv[1])
sys.path.insert(0, os.path.dirname(tool))
spec = importlib.util.spec_from_file_location("rack_role_levels", tool)
cli = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cli)
import rack_levels_engine as eng  # noqa: E402

ls = cli.load_loud_solve()
ls.MIN_CALL_GAP = 0.0
RackError = ls.RackError
MASTER, TRACK = eng.MAIN_PLUGIN, eng.TRACK_PLUGIN


def check(cond, what):
    if not cond:
        print("FAIL: " + what)
        sys.exit(1)


def wav(path):
    with open(path, "wb") as f:
        f.write(b"RIFF" + (40).to_bytes(4, "little") + b"WAVE" + b"fmt " + (16).to_bytes(4, "little") + bytes(16)
                + b"data" + (4).to_bytes(4, "little") + bytes(4))


TRACKS = [("Kick", -22.0, "kick"), ("Snare", -28.0, "snare"), ("Snare Top", -28.0, "snare"), ("Snare Bot", -28.0, "snare"),
          ("Bass", -25.0, "bass"), ("Keys", -21.0, "keys"), ("Hat", -30.0, "hats")]


class Engine:
    """A fake engine: live and staged state, one open job at most, renders of
    the LIVE state only, a hidden learn_* past the first 8 params."""

    def __init__(self, folder, name="rack-fix", sid="SID-1", profile="full", learn=1.0, main_bypassed=False,
                 main_extra=False, learn_taste_only=False, name_suffix=False):
        self.folder, self.name, self.sid, self.profile = folder, name, sid, profile
        self.job, self.calls, self.levels, self.renders, self.n = False, [], {}, [], 0
        self.gain = {"trk:%d" % (i + 1): 0.0 for i in range(len(TRACKS))}
        self.byp = {"ins:10/0": main_bypassed}
        self.staged_gain, self.staged_byp = {}, {}
        self.learn, self.learn_taste_only, self.name_suffix = learn, learn_taste_only, name_suffix
        self.main_extra = main_extra
        self.fail_strip_after = None   # strip.set refuses after N successful ones
        self.refuse_unbypass = False
        self.on_render = None
        self.commits = 0

    def params(self, full):
        fillers = [{"key": "p%d" % i, "value": 0.0} for i in range(8)]
        learn = [{"key": k, "value": self.learn if k == "learn_mid" else 0.0} for k in eng.LEARN_KEYS]
        if self.learn_taste_only:
            learn = [{"key": "learn_taste", "value": 1.0}] + [{"key": k, "value": 0.0} for k in eng.LEARN_KEYS]
        return fillers + learn if full else fillers

    def items(self, full=False):
        out = []
        for i, (n, _raw, _role) in enumerate(TRACKS):
            sid = "trk:%d" % (i + 1)
            ins = [{"id": "ins:%d/0" % (i + 1), "plugin": {"id": TRACK}, "bypass": False, "params": self.params(full)}]
            out.append({"id": sid, "role": "audio", "name": n, "gain_db": self.gain[sid], "output": "bus:11", "inserts": ins})
        main = [{"id": "ins:10/0", "plugin": {"id": MASTER}, "bypass": self.byp["ins:10/0"], "params": []}]
        if self.main_extra:
            main.append({"id": "ins:10/1", "plugin": {"id": "urn:sonora:native:eq"}, "bypass": False, "params": []})
        out.append({"id": "bus:10", "role": "bus", "name": "Main", "output": "master", "gain_db": 0.0, "inserts": main})
        out.append({"id": "bus:11", "role": "bus", "name": "Drum Bus", "output": "bus:10", "gain_db": 0.0,
                    "inserts": [{"id": "ins:11/0", "plugin": {"id": TRACK}, "bypass": False, "params": self.params(full)}]})
        return out

    def begin(self):
        if self.job:
            raise RackError("agent.begin refused: busy, a job is open")
        self.job = True
        self.staged_gain, self.staged_byp = {}, {}

    def commit(self):
        check(self.job, "commit without a job")
        self.gain.update(self.staged_gain)
        self.byp.update(self.staged_byp)
        self.job = False
        self.commits += 1

    def rollback(self):
        check(self.job, "rollback without a job")
        self.job = False

    def call(self, name, args=None):
        args = args or {}
        self.calls.append((name, args))
        if not self.job:
            raise RackError("%s refused: no agent job is open" % name)
        return getattr(self, "t_" + name.replace(".", "_"))(args)

    def t_session_info(self, a):
        return {"ok": True, "data": {"session_id": self.sid, "name": self.name}}

    def t_mixer_read(self, a):
        check(a.get("limit", 25) <= 100, "limit <= 100")
        items, off, lim = self.items(), a.get("offset", 0), a.get("limit", 25)
        nxt = off + lim if off + lim < len(items) else None
        return {"ok": True, "data": {"items": items[off:off + lim], "next_offset": nxt}}

    def t_insert_get(self, a):
        for s in self.items(full=True):
            for i in s["inserts"]:
                if i["id"] == a["insert"]:
                    return {"ok": True, "data": dict(i, strip=s["id"], bypass=self.byp.get(i["id"], False))}
        raise RackError("insert.get refused: no insert %s" % a["insert"])

    def t_strip_set(self, a):
        if self.fail_strip_after is not None:
            if self.fail_strip_after == 0:
                raise RackError("strip.set refused: value out of range")
            self.fail_strip_after -= 1
        self.staged_gain[a["strip"]] = a["gain_db"]
        return {"ok": True}

    def t_insert_bypass(self, a):
        if self.refuse_unbypass and not a["bypass"]:
            raise RackError("insert.bypass refused: engine busy")
        self.staged_byp[a["insert"]] = a["bypass"]
        return {"ok": True}

    def t_render_subset(self, a):
        if self.profile == "careful":
            raise RackError("render.subset refused: needs the full profile")
        self.n += 1
        if self.on_render:
            self.on_render(self.n)
        main_active = not self.byp["ins:10/0"]
        slope = 0.7 if main_active else 1.0
        power = 0.0
        for s in a["strips"]:
            i = int(s.split(":")[1]) - 1
            power += 10 ** ((TRACKS[i][1] + slope * self.gain[s]) / 10)
        name = "render-%d-%d" % (self.n, self.n)
        rel = "Bounced Files/%s.wav" % name
        os.makedirs(os.path.join(self.folder, "Bounced Files"), exist_ok=True)
        real = os.path.join(self.folder, "Bounced Files", name + ("_01.wav" if self.name_suffix else ".wav"))
        wav(real)
        self.levels[os.path.realpath(real)] = 10 * math.log10(power)
        self.renders.append({"strips": list(a["strips"]), "bypassed": self.byp["ins:10/0"], "range": a["range"]})
        return {"ok": True, "data": {"render": name, "file": rel}}

    def writes(self):
        return [c for c in self.calls if c[0] in ("strip.set", "insert.bypass")]

    def client(self):
        engine = self

        class Client:
            job_open = False

            def __init__(self, cmd, env):
                self.first = None
                self.begin()

            def begin(self):
                engine.begin()
                self.job_open = True

            def commit(self, summary="x"):
                engine.commit()
                self.job_open = False

            def rollback(self):
                engine.rollback()
                self.job_open = False

            def call(self, name, args=None):
                return engine.call(name, args)

            def close(self):
                pass
        return Client


def session_dir(tmp, sid="SID-1", name="rack-fix"):
    d = tempfile.mkdtemp(dir=tmp)
    json.dump({"session_id": sid, "name": name}, open(os.path.join(d, "x.sonora"), "w"))
    return d


def roles_file(tmp, extra=None):
    m = {n: r for n, _raw, r in TRACKS}
    m.update(extra or {})
    p = os.path.join(tmp, "roles-%d.json" % len(os.listdir(tmp)))
    json.dump(m, open(p, "w"))
    return p


def run(tmp, engine=None, extra_args=(), roles=None, folder=None, **kw):
    engine = engine or Engine(folder or tempfile.mkdtemp(dir=tmp), **kw)
    folder = engine.folder
    json.dump({"session_id": engine.sid, "name": engine.name}, open(os.path.join(folder, "x.sonora"), "w"))
    out = os.path.join(tmp, "gains-%d.json" % len(os.listdir(tmp)))
    argv = [folder, "--endpoint", "/x/sock", "--roles", roles or roles_file(tmp), "--out", out, *extra_args]
    measure = lambda p: engine.levels[os.path.realpath(p)]
    o, e = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(o), contextlib.redirect_stderr(e):
        code = cli.main(argv, client_class=engine.client(), measure=measure, sleep=lambda s: None)
    return code, o.getvalue(), e.getvalue(), engine, out


with tempfile.TemporaryDirectory() as tmp:
    # Happy path, domain nomain: every render heard the committed bypass, every step is its own begin/commit pair,
    # the Main insert ends where it started, the strips keep the new faders, the gains file is written.
    code, out, err, en, gains = run(tmp)
    check(code in (0, 3), "happy path exits 0 or 3: %d %s" % (code, err))
    check(len(en.renders) == 1 + 3 * 5 and not en.renders[0]["bypassed"], "probe and three measured rounds, no Main-active round: %d" % len(en.renders))
    check(all(r["bypassed"] for r in en.renders[1:]), "every measured render followed the committed bypass")
    check(not en.job and en.byp["ins:10/0"] is False, "no job left open, Main bypass restored to the recorded state")
    check(any(abs(v) > 0.1 for v in en.gain.values()) and os.path.exists(gains), "faders committed, gains file written")
    check("level balance within +-1 LU per role is the criterion of THIS step" in out and "within tolerance" not in out,
          "the report states the criterion and never says within tolerance")
    check("role" in out and "M (common error" in out and "with the Master active" not in out, "table and M; no Main-active table")
    doc = json.load(open(gains))
    check(doc["schema"] == 1 and set(doc["gains_db"]) == {"kick", "snare", "bass", "keys", "hats"} and "l_mix0" in doc, "gains file shape")
    check(doc["gains_db"]["snare"] == en.gain["trk:2"] == en.gain["trk:3"], "one value per role = the strips' fader")
    check(en.commits >= 12, "many committed pairs, none nested: %d" % en.commits)
    first = en.calls[0]
    check(first[0] == "session.info", "first read is session.info (the begin is the client's)")
    names = {c[0] for c in en.calls}
    check({"strip.set", "insert.bypass", "insert.get", "mixer.read", "render.subset"} <= names, "tools used: %s" % sorted(names))
    check(all(r["range"] == {"start_s": 119.465, "end_s": 174.465} for r in en.renders[1:]) and en.renders[0]["range"]["end_s"] == 1.0,
          "the default window is the research 115-170 s plus the 4.465 s clock offset, the probe 1 s")
    check("119.465-174.465" in out, "the table shows each row's window")
    code, out, err, en2, _ = run(tmp, extra_args=["--window", "10", "20"])
    check(all(r["range"] == {"start_s": 10.0, "end_s": 20.0} for r in en2.renders[1:]), "--window overrides in session time")

    # --domain main: no bypass at all, the _main_ targets.
    code, out, err, en, _ = run(tmp, extra_args=["--domain", "main"])
    check(not [c for c in en.calls if c[0] == "insert.bypass"] and "never claimed 0" in out, "domain main: no bypass, spread floor stated")

    # The restore returns to the RECORDED state; a Main insert already bypassed refuses a start.
    code, out, err, en, _ = run(tmp, main_bypassed=True)
    check(code == 1 and "ins:10/0" in err and "--main-was-bypassed" in err and not en.writes(), "0d refuses and writes nothing: %s" % err)
    code, out, err, en, _ = run(tmp, main_bypassed=True, extra_args=["--main-was-bypassed"])
    check(code in (0, 3) and en.byp["ins:10/0"] is True, "override runs and restores to bypassed: %s" % err)

    # Refusals before any write: marker, Main contents, roles file strip, Careful profile, identity.
    for what, kw, want in (("no marker", {"name": "my song"}, "rack-"), ("Main with another insert", {"main_extra": True}, "only the Finisher"),
                           ("Careful profile", {"profile": "careful"}, "Full agent profile"),
                           ("learn all zero", {"learn": 0.0}, "Learn"), ("learn_taste alone", {"learn": 0.0, "learn_taste_only": True}, "Learn")):
        code, out, err, en, _ = run(tmp, **kw)
        check(code == 1 and want in err and not en.writes() and not en.job, "%s refused before any write: %d %s" % (what, code, err))
    code, out, err, en, _ = run(tmp, roles=roles_file(tmp, {"Ghost": "kick"}))
    check(code == 1 and "Ghost" in err and not en.writes(), "a roles-file strip missing from the session: %s" % err)
    code, out, err, en, _ = run(tmp, extra_args=["--no-learn-ok"], learn=0.0)
    check(code in (0, 3), "--no-learn-ok runs: %s" % err)
    gets = [c for c in en.calls if c[0] == "insert.get" and c[1]["insert"] != "ins:10/0"]
    check(not gets, "--no-learn-ok does not read learn_*")
    code, out, err, en, _ = run(tmp)
    check([c for c in en.calls if c[0] == "insert.get" and c[1]["insert"].startswith("ins:1")], "learn_* read with insert.get (mixer.read hides them)")
    bad = Engine(tempfile.mkdtemp(dir=tmp), sid="OTHER")
    d = session_dir(tmp)
    argv = [d, "--endpoint", "/x", "--roles", roles_file(tmp), "--out", os.path.join(tmp, "g-id.json")]
    e = io.StringIO()
    with contextlib.redirect_stderr(e):
        code = cli.main(argv, client_class=bad.client(), measure=None, sleep=lambda s: None)
    check(code == 1 and "another session" in e.getvalue() and not bad.writes(), "session id mismatch refuses: %s" % e.getvalue())
    json.dump({"name": "rack-x"}, open(os.path.join(d, "x.sonora"), "w"))
    e = io.StringIO()
    with contextlib.redirect_stderr(e):
        code = cli.main(argv, client_class=bad.client(), measure=None, sleep=lambda s: None)
    check(code == 1 and "session_id" in e.getvalue(), "a session file without an id refuses: %s" % e.getvalue())

    # An exception with a job open (strip.set refused): rollback, a restore job, the loud error, no clamped retry.
    en = Engine(tempfile.mkdtemp(dir=tmp))
    en.fail_strip_after = 2
    code, out, err, en, _ = run(tmp, engine=en)
    sets = [c for c in en.calls if c[0] == "strip.set"]
    check(code == 1 and "strip.set refused" in err and "trk:3" in err and len(sets) == 3, "refused strip named, no retry: %s %d" % (err, len(sets)))
    check(en.byp["ins:10/0"] is False and not en.job, "restored after an exception with a job open")

    # A signal mid-pass restores.
    en = Engine(tempfile.mkdtemp(dir=tmp))
    en.on_render = lambda n: signal.raise_signal(signal.SIGTERM) if n == 9 else None
    code, out, err, en, _ = run(tmp, engine=en)
    check(code == 1 and "interrupted by SIGTERM" in err and en.byp["ins:10/0"] is False and not en.job, "SIGTERM restores: %d %s" % (code, err))
    check(signal.getsignal(signal.SIGTERM) == signal.SIG_DFL, "the handler is put back")

    # A refused restore: the first line is the loud one, with the ids and the faders written so far.
    en = Engine(tempfile.mkdtemp(dir=tmp))
    en.refuse_unbypass = True
    code, out, err, en, _ = run(tmp, engine=en)
    check(code == 1 and err.splitlines()[0] == "MAIN BYPASS LEFT ON: ins:10/0", "first line is the loud one: %r" % err)
    check("faders written so far" in err and "trk:1" in err and en.byp["ins:10/0"] is True, "faders listed, bypass still on")

    # Zero stem: the role is named, no strip fader written, and the un-bypass still runs.
    en = Engine(tempfile.mkdtemp(dir=tmp))
    en.on_render = None
    TRACKS_SAVE = list(TRACKS)
    TRACKS[1] = ("Snare", -200.0, "snare")
    TRACKS[2] = ("Snare Top", -200.0, "snare")
    TRACKS[3] = ("Snare Bot", -200.0, "snare")
    code, out, err, en, _ = run(tmp, engine=en)
    TRACKS[:] = TRACKS_SAVE
    check(code == 1 and "snare" in err and not [c for c in en.calls if c[0] == "strip.set"] and en.byp["ins:10/0"] is False,
          "silent stem refused, nothing written, restored: %s" % err)

    # Bleed (not silent: above the -70 LUFS gate, under the -50 guard): refused by the pre-write guard with the role and
    # window named, no strip fader written, the Main bypass restored.
    en = Engine(tempfile.mkdtemp(dir=tmp))
    TRACKS_SAVE = list(TRACKS)
    for i in (1, 2, 3):
        TRACKS[i] = (TRACKS[i][0], -62.0, "snare")
    code, out, err, en, _ = run(tmp, engine=en)
    TRACKS[:] = TRACKS_SAVE
    check(code == 1 and "snare" in err and "bleed" in err and "119.465-174.465" in err
          and not [c for c in en.calls if c[0] == "strip.set"] and en.byp["ins:10/0"] is False,
          "bleed stem refused before any write, window named, restored: %s" % err)

    # Render file: from the answer, `_NN` fallback, bounded wait.
    code, out, err, en, _ = run(tmp, name_suffix=True)
    check(code in (0, 3), "the _NN file is found through bounce_candidates: %s" % err)
    d = tempfile.mkdtemp(dir=tmp)
    try:
        eng.wait_for_render(d, {"render": "r-1", "file": "Bounced Files/r-1.wav"}, ls.wav_complete, ls.bounce_candidates, polls=3, sleep=lambda s: None)
        check(False, "a render that never appears must fail")
    except eng.EngineError as e:
        check("r-1.wav" in str(e), "bounded wait names the file: %s" % e)

    # mixer.read is paged to the end at limit 100.
    class Pager:
        job_open = True

        def __init__(self):
            self.pages = []

        def call(self, name, args):
            self.pages.append(args)
            off = args["offset"]
            return {"data": {"items": [{"id": "trk:%d" % i} for i in range(off, min(off + args["limit"], 230))],
                             "next_offset": off + 100 if off + 100 < 230 else None}}

        def commit(self, s):
            pass
    pg = Pager()
    items = eng.read_all_strips(pg)
    check(len(items) == 230 and [p["offset"] for p in pg.pages] == [0, 100, 200] and all(p["limit"] == 100 for p in pg.pages), "paged to the end")

    # CLI surface: --endpoint required, no hand-mix argument, no overwrite.
    for argv in ([tmp, "--roles", "r", "--out", "o"], [tmp, "--endpoint", "e", "--roles", "r", "--out", "o", "--reference", "x.wav"]):
        with contextlib.redirect_stderr(io.StringIO()):
            try:
                cli.main(argv)
                check(False, "usage error expected")
            except SystemExit as e:
                check(e.code == 2, "argparse exit 2")
    existing = os.path.join(tmp, "exists.json")
    open(existing, "w").write("{}")
    with contextlib.redirect_stderr(io.StringIO()):
        check(cli.main([tmp, "--endpoint", "e", "--roles", "r", "--out", existing]) == 2, "an existing --out is not overwritten (exit 2)")
    src = open(tool).read()
    check("--reference" not in src and "hand mix" not in src.replace("hand mix at run time", ""), "no hand-mix argument in the tool")

    # The real client: first tool call is agent_begin with this tool's intent; names carry no dots. A one-line MCP server stands in.
    server = os.path.join(tmp, "srv.py")
    log = os.path.join(tmp, "srv.log")
    wrapper = os.path.join(tmp, "srv.sh")
    open(wrapper, "w").write("#!/bin/sh\nexec %s %s\n" % (sys.executable, server))
    os.chmod(wrapper, 0o755)
    open(server, "w").write("""
import json, sys
log = open(%r, 'a')
for line in sys.stdin:
    m = json.loads(line)
    if 'id' not in m:
        continue
    if m['method'] == 'tools/call':
        log.write(json.dumps(m['params']) + '\\n'); log.flush()
        res = {'content': [{'type': 'text', 'text': '{}'}]} if m['params']['name'] == 'agent_begin' else {'isError': True, 'content': [{'type': 'text', 'text': 'refused'}]}
    else:
        res = {}
    print(json.dumps({'jsonrpc': '2.0', 'id': m['id'], 'result': res}), flush=True)
""" % log)
    d = session_dir(tmp)
    os.environ["SONORA_AGENT_TOKEN"] = "t"
    with contextlib.redirect_stderr(io.StringIO()):
        code = cli.main([d, "--endpoint", "/x", "--roles", roles_file(tmp), "--out", os.path.join(tmp, "g-real.json"),
                         "--agent", wrapper])
    calls = [json.loads(l) for l in open(log)]
    check(code == 1, "the stand-in server refuses the rest: %d" % code)
    check(calls[0]["name"] == "agent_begin" and calls[0]["arguments"]["intent"].startswith("rack-role-levels:")
          and calls[0]["arguments"]["mode"] == "auto", "first call is agent_begin with this tool's intent: %r" % calls[0])
    check(all("." not in c["name"] for c in calls), "tool names have no dots: %r" % [c["name"] for c in calls])
print("ok")
