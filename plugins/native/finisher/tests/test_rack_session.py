# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/build-rack-session.py and tools/rack-acceptance.py (plan
finisher.role_rack G4) on a synthetic 3-track backup made here: no audio or
name from a real session. Usage: test_rack_session.py BUILD_TOOL ACCEPT_TOOL
"""
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import zipfile

build_tool, accept_tool = sys.argv[1], sys.argv[2]


def check(cond, what):
    if not cond:
        print("FAIL: " + what)
        sys.exit(1)


def run(tool, *args):
    p = subprocess.run([sys.executable, "-I", tool, *args], capture_output=True)
    return p.returncode, p.stdout.decode(), p.stderr.decode()


def region(rid, src):
    return {"id": rid, "name": "r", "position": 0, "length": 100, "source": [{"id": src, "channel": 0}],
            "source_offset": 0, "gain_db": 0.0, "mute": False,
            "fade_in": {"length": 0, "shape": "linear"}, "fade_out": {"length": 0, "shape": "linear"}}


def track(tid, name, ch, mute, src, pan):
    eq = {"id": tid + 500, "slot": 0, "plugin": {"format": "lv2", "id": "urn:sonora:native:eq", "name": "EQ",
          "version": "1.0"}, "active": True, "bypass": False, "params": []}
    return {"id": tid, "kind": "audio", "name": name, "colour": 0, "channels": ch, "input": [0], "monitor": "auto",
            "gain_db": -3.5, "pan": pan, "mute": mute, "solo": False, "solo_safe": False, "track_punch": True,
            "filters": {"hp": {"on": True, "hz": 80.0, "slope": 12}}, "active_playlist": tid + 1,
            "inserts": [eq], "sends": [{"id": tid + 600, "slot": 0, "bus": 9000, "level_db": 0.0}],
            "output": 9000, "automation_mode": "read",
            "automation": [{"param": "volume", "points": [[0, 0.0]]}, {"param": "plugin", "points": [[0, 1.0]]}],
            "playlists": [{"id": tid + 1, "name": "Main", "regions": [region(tid + 2, src)]}]}


def source(sid, path):
    return {"id": sid, "path": path, "channels": 1, "length": 100, "format": "int24", "time_reference": 0,
            "umid": "0" * 64, "kind": "imported"}


def make_backup(path):
    doc = {"sonora_session": 37, "written_by": "t", "save_generation": 9, "name": "fixture", "sample_rate": 48000,
           "audio_format": "int24", "timecode": {"origin": 0, "fps": "30"},
           "tempo": [{"at": 0, "bpm": 120.0, "meter": [4, 4]}], "transport": {},
           "monitor_bus": {"outputs": [0, 1], "gain_db": 0.0, "inserts": [{"id": 1}]},
           "sources": [source(1, "Audio Files/a.wav"), source(2, "Audio Files/b.wav"),
                       source(3, "Audio Files/c.wav"), source(4, "Audio Files/ref.wav")],
           "midi_sources": [],
           "tracks": [track(100, "Trk A", 1, False, 1, -0.5), track(200, "Trk B", 1, False, 2, 0.5),
                      track(300, "Trk C", 2, False, 3, 0.0), track(400, "Ref", 2, True, 4, 0.0)],
           "buses": [{"id": 9000, "name": "Hand Bus", "inserts": [{"id": 7}]}], "groups": [{"id": 1}],
           "folders": [], "markers": [], "session_id": "x", "left_takes": [], "click": {"mute": True}}
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("fx/", "")
        z.writestr("fx/fx.sonora", json.dumps(doc))
        z.writestr("fx/Session File Backups/fx.old.sonora", "{}")
        for n in ("a", "b", "c", "ref"):
            z.writestr("fx/Audio Files/%s.wav" % n, n.encode() * 10)


def make_data(d):
    os.makedirs(d)
    ids = ["role_kick", "role_snare", "role_vocal_lead", "role_drum_bus", "role_guitar_bus", "role_vocal_bus"]
    json.dump({"profiles": [{"id": i} for i in ids]}, open(os.path.join(d, "profiles_track.json"), "w"))
    json.dump({"profiles": [{"id": "balanced"}, {"id": "dense", "modern": {}}]}, open(os.path.join(d, "profiles_master.json"), "w"))


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def tree(root):
    return sorted((os.path.relpath(os.path.join(d, f), root), sha(os.path.join(d, f)))
                  for d, _, fs in os.walk(root) for f in fs)


with tempfile.TemporaryDirectory() as tmp:
    zp, data = os.path.join(tmp, "b.zip"), os.path.join(tmp, "data")
    make_backup(zp)
    make_data(data)
    zsha = sha(zp)
    roles = os.path.join(tmp, "roles.json")
    json.dump({"Trk A": "kick", "Trk B": "snare", "Trk C": "vocal_lead"}, open(roles, "w"))
    base = ["--backup", zp, "--roles", roles, "--data", data]

    o1, o2 = os.path.join(tmp, "one", "s"), os.path.join(tmp, "two", "s")
    os.makedirs(os.path.dirname(o1))
    os.makedirs(os.path.dirname(o2))
    rc, _, err = run(build_tool, *base, "--out", o1)
    check(rc == 0, "build ok: " + err)
    check(run(build_tool, *base, "--out", o2)[0] == 0, "second build ok")
    check(tree(o1) == tree(o2), "same input, same bytes (session file and audio)")
    check(sha(zp) == zsha, "backup zip untouched")

    s = json.load(open(os.path.join(o1, "s.sonora")))
    check([t["name"] for t in s["tracks"]] == ["Trk A", "Trk B", "Trk C"], "muted reference not imported")
    check([b["name"] for b in s["buses"]] == ["Main", "Sala", "Drum Bus", "Vocal Bus"], "buses: Main, Sala, groups used")
    kinds = [i["plugin"]["id"] for t in s["tracks"] for i in t["inserts"]]
    check(kinds == ["urn:sonora:native:finisher_track-mono"] * 2 + ["urn:sonora:native:finisher_track"], "one Track Finisher each")
    p = {x["key"]: x["value"] for x in s["tracks"][0]["inserts"][0]["params"]}
    check(p == {"engine": 1.0, "role": 1.0, "learn_taste": 0.0}, "Modern, role index, learn_taste off: %r" % p)
    master = [i for b in s["buses"] if b["name"] == "Main" for i in b["inserts"]]
    check(len(master) == 1 and {x["key"]: x["value"] for x in master[0]["params"]}.get("role") == 1.0
          and "profile" not in {x["key"] for x in master[0]["params"]}, "Main Finisher role Dense, profile left at its default")
    check(s["tracks"][0]["gain_db"] == 0.0 and s["tracks"][0]["pan"] == -0.5, "static fader zeroed, pan from the backup")
    check([a["param"] for a in s["tracks"][0]["automation"]] == ["volume"], "only volume lanes copied")
    check("filters" not in s["tracks"][0], "backup strip filters not carried")
    check(len(s["sources"]) == 3 and os.path.isfile(os.path.join(o1, "Audio Files", "a.wav")), "raw audio copied")
    check("Hand Bus" not in json.dumps(s) and s["groups"] == [], "hand-made buses and groups dropped")
    flat = []

    def walk(o):
        if isinstance(o, dict):
            if isinstance(o.get("id"), int) and ("slot" in o or "name" in o):
                flat.append(o["id"])
            [walk(v) for v in o.values()]
        elif isinstance(o, list):
            [walk(v) for v in o]
    walk(s)
    check(len(flat) == len(set(flat)), "ids unique %r" % sorted(flat))

    rc, out, _ = run(build_tool, "--check", o1)
    check(rc == 0 and "gate ok" in out, "check passes on the rack session")
    # Check counts EQ inserts and buses and fails above the gate.
    bad = dict(s, buses=[dict(s["buses"][0], name="b%d" % i) for i in range(7)])
    bp = os.path.join(tmp, "bad.sonora")
    json.dump(bad, open(bp, "w"))
    rc, out, _ = run(build_tool, "--check", bp)
    check(rc == 1 and "buses 7 > 6" in out, "7 buses fail the gate")
    eq = {"plugin": {"id": "urn:sonora:native:eq-mono", "name": "AS EQ"}}
    bad = dict(s, tracks=[dict(s["tracks"][0], inserts=[eq] * 21)])
    json.dump(bad, open(bp, "w"))
    rc, out, _ = run(build_tool, "--check", bp)
    check(rc == 1 and "EQ inserts 21 > 20" in out, "21 EQ inserts fail the gate")

    before = tree(o1)
    rc, _, err = run(build_tool, *base, "--out", o1)
    check(rc == 2 and "already holds" in err and tree(o1) == before, "refuses an existing session folder")

    # Roles errors: unmapped, unknown, and the generated map written for editing.
    json.dump({"Trk A": "kick", "Trk B": "snare"}, open(roles, "w"))
    rc, _, err = run(build_tool, "--backup", zp, "--roles", roles, "--data", data, "--out", os.path.join(tmp, "o3"))
    check(rc == 2 and "Trk C" in err and not os.path.exists(os.path.join(tmp, "o3")), "unmapped track stops, nothing written")
    json.dump({"Trk A": "kick", "Trk B": "nope", "Trk C": "skip"}, open(roles, "w"))
    rc, _, err = run(build_tool, "--backup", zp, "--roles", roles, "--data", data, "--out", os.path.join(tmp, "o4"))
    check(rc == 2 and "nope" in err and not os.path.exists(os.path.join(tmp, "o4")), "unknown role stops")
    json.dump({"Trk A": "kick", "Trk B": "snare", "Trk C": "skip"}, open(roles, "w"))
    o5 = os.path.join(tmp, "o5")
    check(run(build_tool, "--backup", zp, "--roles", roles, "--data", data, "--out", o5)[0] == 0, "skip leaves a track out")
    check(len(json.load(open(os.path.join(o5, "o5.sonora")))["tracks"]) == 2, "skipped track absent")

    gen = os.path.join(tmp, "o6", "roles.json")
    rc, _, err = run(build_tool, "--backup", zp, "--roles", gen, "--data", data, "--out", os.path.join(tmp, "o6"))
    check(rc == 2 and json.load(open(gen)) == {"Trk A": None, "Trk B": None, "Trk C": None},
          "generated roles.json lists unmapped names (null) and stops")
    rc, _, err = run(build_tool, "--backup", zp, "--roles", gen, "--data", data, "--out", os.path.join(tmp, "o6"))
    check(rc == 2 and "no role" in err, "rerun reads the roles file, still stops until edited")
    json.dump({"Trk A": "kick", "Trk B": "snare", "Trk C": "vocal_lead"}, open(gen, "w"))
    check(run(build_tool, "--backup", zp, "--roles", gen, "--data", data, "--out", os.path.join(tmp, "o6"))[0] == 0,
          "edited roles.json inside the new folder is accepted")

    # --gain keep-hand-fader keeps the backup's fader.
    o7 = os.path.join(tmp, "o7")
    check(run(build_tool, *base, "--gain", "keep-hand-fader", "--out", o7)[0] == 0, "keep-hand-fader builds")
    check(json.load(open(os.path.join(o7, "o7.sonora")))["tracks"][0]["gain_db"] == -3.5, "fader kept on request")

    # Untrusted source paths: ../ and absolute entries are refused, nothing left behind.
    for i, bad_path in enumerate(["../escape.wav", "/abs/escape.wav", "Audio Files/../../x.wav"]):
        zb = os.path.join(tmp, "bad%d.zip" % i)
        with zipfile.ZipFile(zp) as zin, zipfile.ZipFile(zb, "w") as zout:
            for n in zin.namelist():
                d = zin.read(n)
                if n == "fx/fx.sonora":
                    d = d.replace(b"Audio Files/a.wav", bad_path.encode())
                zout.writestr(n, d)
        ob = os.path.join(tmp, "ob%d" % i)
        rc, _, err = run(build_tool, "--backup", zb, "--roles", roles, "--data", data, "--out", ob)
        check(rc == 2 and "unsafe audio path" in err and not os.path.exists(ob), "unsafe path %r refused, no folder" % bad_path)
    check(not os.path.exists(os.path.join(tmp, "escape.wav")), "nothing written outside")

    # A failure after the folder exists removes it (missing audio is caught before; force a late one).
    # Default rules: muted-guitar naming and alternate takes map to skip.
    rules = json.load(open(os.path.join(os.path.dirname(build_tool), "rack-role-rules.json")))["rules"]
    import re
    def rule(n):
        return [r for p, r in rules if re.fullmatch(p, n, re.I)][:1]
    check(rule("Baixo M") == ["skip"] and rule("CX.Tratada") == ["snare"] and rule("BaixoL") == ["bass"],
          "skip rule for the muted second bass; the treated snare is kept")
    check(all(rule(n) == ["guitar_base"] for n in ("Guit L", "Guit L 2", "Guit R", "Guit R 2")),
          "the four raw base guitar strips are guitar_base, not skip")
    check(rule("Guit R.dup1") == ["skip"] and rule("Guit R 2.dup1") == ["skip"] and rule("Gtr X dup1") == ["skip"]
          and rule("Riff A") == ["guitar_riff"], "dup1 guitar copies stay skipped, riffs stay riffs")

    check(rule("Guit L.dup1") == ["skip"] and rule("BMB.dup1") == ["kick"], "dup1 guitars skipped, a kick dup kept")

    # Default rules end to end: guitar_base strips imported (pan kept, on the Guitar Bus), dup1/muted-bass skipped.
    gdata = os.path.join(tmp, "gdata")
    os.makedirs(gdata)
    gids = ["role_kick", "role_snare", "role_guitar_base", "role_guitar_riff", "role_vocal_lead", "role_vocal_texture", "role_bass",
            "role_guitar_bus", "role_drum_bus", "role_vocal_bus"]
    json.dump({"profiles": [{"id": i} for i in gids]}, open(os.path.join(gdata, "profiles_track.json"), "w"))
    json.dump({"profiles": [{"id": "balanced"}, {"id": "dense", "modern": {}}]}, open(os.path.join(gdata, "profiles_master.json"), "w"))
    gz = os.path.join(tmp, "g.zip")
    gnames = [("Guit L", -1.0), ("Guit L 2", -1.0), ("Guit R", 1.0), ("Guit R 2", 1.0), ("Guit R.dup1", 1.0),
              ("Guit R 2.dup1", 1.0), ("BaixoM", 0.0), ("CX.Tratada", 0.0), ("Riff A", 0.0), ("Voz", 0.0), ("Voz3", 0.0)]
    with zipfile.ZipFile(zp) as zin:
        gdoc = json.loads(zin.read("fx/fx.sonora"))
    gdoc["tracks"] = [track(100 + 100 * i, n, 1, False, 1, pan) for i, (n, pan) in enumerate(gnames)]
    with zipfile.ZipFile(gz, "w") as z:
        z.writestr("fx/fx.sonora", json.dumps(gdoc))
        for n in ("a", "b", "c", "ref"):
            z.writestr("fx/Audio Files/%s.wav" % n, n.encode() * 10)
    gbase = ["--backup", gz, "--data", gdata]
    g0 = os.path.join(tmp, "g0")
    rc, _, err = run(build_tool, *gbase, "--out", g0)
    check(rc == 0, "default rules build: " + err)
    gs = json.load(open(os.path.join(g0, "g0.sonora")))
    names = [t["name"] for t in gs["tracks"]]
    check(names == ["Guit L", "Guit L 2", "Guit R", "Guit R 2", "CX.Tratada", "Riff A", "Voz", "Voz3"],
          "guitar_base strips present, dup1 and muted bass absent: %r" % names)
    base_role = float(gids.index("role_guitar_base") + 1)
    check([t["pan"] for t in gs["tracks"][:4]] == [-1.0, -1.0, 1.0, 1.0], "base guitar pans kept hard L/R")
    check(all({x["key"]: x["value"] for x in t["inserts"][0]["params"]}["role"] == base_role for t in gs["tracks"][:4]),
          "base strips carry the guitar_base role")
    gbus = {b["name"]: b["id"] for b in gs["buses"]}
    check(all(t["output"] == gbus["Guitar Bus"] for t in gs["tracks"][:4] + gs["tracks"][5:6]), "base and riff on the Guitar Bus")
    check(all(t["gain_db"] == 0.0 for t in gs["tracks"]), "default gain stays zero")
    rc, out, _ = run(build_tool, "--check", g0)
    check(rc == 0 and "gate ok" in out and len(gs["buses"]) <= 5
          and not any("eq" in i["plugin"]["id"].split(":")[-1] for t in gs["tracks"] for i in t["inserts"]),
          "bus/EQ gate passes with the guitar base (<= 5 buses, no EQ)")

    # --gain role-level: one proposed trim per role, from the plan's level-re-mix targets; opt-in only.
    g1 = os.path.join(tmp, "g1")
    rc, out, err = run(build_tool, *gbase, "--gain", "role-level", "--gain-offset-db", "0", "--out", g1)
    check(rc == 0 and "PROPOSALS" in out and "plan row snare" in out, "role-level builds and labels its proposals: " + err)
    gl = {t["name"]: t["gain_db"] for t in json.load(open(os.path.join(g1, "g1.sonora")))["tracks"]}
    check(gl["CX.Tratada"] == 8.0 and gl["Riff A"] == 4.0 and gl["Voz"] == 0.0 and gl["Guit L"] == 0.0,
          "role-level trims: snare +8, riff +4, lead vocal 0, base 0: %r" % gl)
    check(set(gl) == set(names), "role-level changes gain only")
    sj = json.load(open(os.path.join(g1, "g1.sonora")))
    check(sj["session_id"] != gs["session_id"], "role-level session differs from the zero one")
    sys.path.insert(0, os.path.dirname(build_tool))
    import importlib.util
    spec = importlib.util.spec_from_file_location("brs", build_tool)
    brs = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(brs)
    tab = brs.role_gain_table()
    want = {"snare": 8.0, "kick": -5.5, "guitar_riff": 4.0, "guitar_lead": 6.5, "guitar_clean": -3.0, "bass": -1.0,
            "overheads": -2.5, "vocal_backs": -6.5, "keys": 2.5, "vocal_lead": 0.0, "hats": -25.0}
    check(all(tab[r][0] == v for r, v in want.items()), "gain table recomputed from the plan rows: %r" % tab)
    gain_json = json.load(open(brs.GAINS))
    check(all(r["source"] for r in list(gain_json["derived"].values()) + list(gain_json["fixed"].values())),
          "every gain row names its source")
    emitted_roles = {r for _, r in rules if r != "skip"}
    check(emitted_roles <= set(tab), "every role the rules emit has a gain row (maybe zero): %r" % sorted(emitted_roles - set(tab)))
    # Every role the rules emit exists in the real profile data once aliases
    # are resolved through roles_default.json (a rule naming an alias or a
    # role without a profile made the builder stop with a RackError).
    real = os.path.join(os.path.dirname(build_tool), "..", "plugins", "native", "finisher", "data")
    track_ids = {p["id"][5:] for p in json.load(open(os.path.join(real, "profiles_track.json")))["profiles"]
                 if p["id"].startswith("role_")}
    alias = json.load(open(os.path.join(real, "roles_default.json")))["aliases"]
    emitted = {r for _, r in rules if r != "skip"}
    check(all(alias.get(r, r) in track_ids for r in emitted), "every emitted role exists: %r" %
          sorted(r for r in emitted if alias.get(r, r) not in track_ids))
    check(not (set(alias) & track_ids), "an alias is never a role of its own")

    # Level-neutral role-level: the default offset keeps the zero-gain power sum.
    import math
    raw = brs.role_raw_levels()
    check(raw["vocal_lead"] == 0.0 and "toms" not in raw, "raw levels come from the derived rows only")
    off = brs.level_neutral_offset_db(["vocal_lead", "snare"], tab, raw)
    p_v, p_s = 10 ** (raw["vocal_lead"] / 10), 10 ** (raw["snare"] / 10)
    want_off = 10 * math.log10((p_v * 10 ** (tab["vocal_lead"][0] / 10) + p_s * 10 ** (tab["snare"][0] / 10)) / (p_v + p_s))
    check(abs(off - want_off) <= 0.05 and off > 0, "offset math: %r vs %r" % (off, want_off))
    after = [tab[r][0] - off for r in ("vocal_lead", "snare")]
    power = p_v * 10 ** (after[0] / 10) + p_s * 10 ** (after[1] / 10)
    check(abs(10 * math.log10(power / (p_v + p_s))) <= 0.06, "gains minus the offset keep the zero-gain power")
    check(brs.level_neutral_offset_db(["hats", "toms"], tab, raw) == 0.0, "no measured role: offset 0")
    check(brs.level_neutral_offset_db(["bass", "kick"], {"bass": (0.0, ""), "kick": (0.0, "")}, raw) == 0.0,
          "zero gains: offset 0")
    g2, g3 = os.path.join(tmp, "g2"), os.path.join(tmp, "g3")
    rc, out, err = run(build_tool, *gbase, "--gain", "role-level", "--out", g2)
    check(rc == 0 and "level-neutral offset" in out, "default role-level prints its offset: " + err)
    gd = {t["name"]: t["gain_db"] for t in json.load(open(os.path.join(g2, "g2.sonora")))["tracks"]}
    off_s = brs.level_neutral_offset_db(["snare", "guitar_riff", "vocal_lead"]
                                        + ["guitar_base"] * 4, tab, raw)
    check(gd["CX.Tratada"] == round(8.0 - off_s, 1) and gd["Guit L"] == round(0.0 - off_s, 1) and off_s > 0,
          "built gains = proposal - offset: %r %r" % (gd, off_s))
    rc, out, err = run(build_tool, *gbase, "--gain", "role-level", "--gain-offset-db", "2.5", "--out", g3)
    gd3 = {t["name"]: t["gain_db"] for t in json.load(open(os.path.join(g3, "g3.sonora")))["tracks"]}
    check(rc == 0 and gd3["CX.Tratada"] == 5.5 and gd3["Voz"] == -2.5, "--gain-offset-db overrides: %r" % gd3)
    check(all(t["gain_db"] == 0.0 for t in json.load(open(os.path.join(g0, "g0.sonora")))["tracks"]),
          "--gain zero unchanged")

    # The session `name` is the marker tools/rack-role-levels.py requires; the file name stays the basename.
    check(json.load(open(os.path.join(o1, "s.sonora")))["name"] == "rack-s", "name marker rack-<basename>")
    check(json.load(open(os.path.join(g0, "g0.sonora")))["name"] == "rack-g0", "marker on every mode")
    orack = os.path.join(tmp, "rack-already")
    check(run(build_tool, *base, "--out", orack)[0] == 0
          and json.load(open(os.path.join(orack, "rack-already.sonora")))["name"] == "rack-already",
          "a basename that already starts with rack- is unchanged")

    # The other three modes are byte-identical to the builder before --gain measured, up to the marker:
    # hashes of the session file with its top-level name put back, taken from that builder.
    def norm_sha(folder, basename):
        doc = json.load(open(os.path.join(folder, basename + ".sonora")))
        doc["name"] = basename
        return hashlib.sha256((json.dumps(doc, indent=2) + "\n").encode("utf-8")).hexdigest()
    got = {"zero": norm_sha(o1, "s"), "keep": norm_sha(o7, "o7"), "role-level": norm_sha(g1, "g1")}
    gold = {"zero": "9d2865d7e0a81b64e9105e25e25bf0071c147e9eac377bf02b8227f2f2d7576b",
            "keep": "c2871690b525aea0c9680c018902b3a4beef8892bed12f2bca5ffaf7bff2e576",
            "role-level": "8f49c7769a7012515fd51f9122e6c9e39ddd77f193980ecd861291938a0a2321"}
    check(got == gold, "zero, keep-hand-fader and role-level sessions unchanged: %r" % got)

    # --gain measured: one value per role from the gains file, applied to every strip of the role.
    def gfile(name, **doc):
        path = os.path.join(tmp, name)
        body = {"schema": 1, "gains_db": {}, "l_mix0": -20.0, "c": 0.0, "window_s": [115, 170], "targets_sha": "x", "pass": 2}
        body.update(doc)
        open(path, "w").write(json.dumps(body))
        return path
    gm = gfile("gm.json", gains_db={"snare": 8.0, "vocal_lead": -2.25, "vocal_texture": -1.04, "guitar_riff": 1.04})
    m1 = os.path.join(tmp, "m1")
    rc, _, err = run(build_tool, *gbase, "--gain", "measured", "--gains-file", gm, "--out", m1)
    check(rc == 0, "measured builds: " + err)
    ms = json.load(open(os.path.join(m1, "m1.sonora")))
    mg = {t["name"]: t["gain_db"] for t in ms["tracks"]}
    check(mg["CX.Tratada"] == 8.0 and mg["Voz"] == -2.2 and mg["Riff A"] == 1.0 and mg["Guit L"] == 0.0 and mg["Voz3"] == -1.0,
          "gains applied per role, absent role 0.0, rounded 0.1: %r" % mg)
    check(ms["name"] == "rack-m1" and run(build_tool, "--check", m1)[0] == 0, "measured session keeps the marker and the gate")
    m2 = os.path.join(tmp, "m2")
    gm2 = gfile("gm2.json", gains_db={"snare": 7.0})
    run(build_tool, *gbase, "--gain", "measured", "--gains-file", gm2, "--out", m2)
    check(json.load(open(os.path.join(m1, "m1.sonora")))["session_id"] != json.load(open(os.path.join(m2, "m2.sonora")))["session_id"],
          "the digest changes with the file")
    for what, kw, want in (("unknown role", {"gains_db": {"theremin": 1.0}}, "unknown role"),
                           ("outside the range", {"gains_db": {"snare": 24.5}}, "outside"),
                           ("below the range", {"gains_db": {"snare": -61.0}}, "outside"),
                           ("non-finite", {"gains_db": {"snare": float("nan")}}, "finite"),
                           ("string", {"gains_db": {"snare": "3"}}, "finite")):
        bad = gfile("bad.json", **kw)
        rc, _, err = run(build_tool, *gbase, "--gain", "measured", "--gains-file", bad, "--out", os.path.join(tmp, "mb"))
        check(rc == 2 and want in err and not os.path.exists(os.path.join(tmp, "mb")), "refuses %s: %s" % (what, err))
    for what, args_, want in (("a missing file", ["--gain", "measured", "--gains-file", os.path.join(tmp, "nope.json")], "cannot read"),
                              ("no file", ["--gain", "measured"], "needs --gains-file"),
                              ("another mode", ["--gain", "zero", "--gains-file", gm], "needs --gain measured"),
                              ("an offset", ["--gain", "measured", "--gains-file", gm, "--gain-offset-db", "1"], "role-level")):
        rc, _, err = run(build_tool, *gbase, *args_, "--out", os.path.join(tmp, "mb"))
        check(rc == 2 and want in err and not os.path.exists(os.path.join(tmp, "mb")), "refuses %s: %s" % (what, err))

    # --write-report --compare with a real-shaped `sonora-analyze compare` JSON (no "status").
    cmp_json = {"schema": "sonora.measure_report", "version": 1, "kind": "compare",
                "source": "A:hand.wav vs B:rack.wav", "sample_rate": 48000,
                "sections": [{"start_s": 0, "end_s": 6, "duration_s": 6, "frames": 288000}],
                "loudness": {"integrated_lufs": -11.5, "lra_lu": 3.7, "true_peak_dbtp": -1.7, "crest_db": 12.8,
                             "crest400_db": 11.6, "level_re_mix_lu": None},
                "stereo": {"correlation": 0.88, "side_mid_db": -12.0,
                           "bands": [{"name": "<150", "correlation": 0.9, "side_mid_db": -14.0}]},
                "tolerances": {"lufs": 1, "band_db": 1.5, "tone_band_db": 1.5},
                "cut_here_rule": {"below_strongest_db": 30, "reference_db": -2.5},
                "bands": [{"center_hz": 40.0, "level_db": -20.0, "target_db": -16.0, "gain_db": 4.0, "cut_here": False},
                          {"center_hz": 1000.0, "level_db": -20.0, "target_db": -20.5, "gain_db": -0.5, "cut_here": False},
                          {"center_hz": 63.0, "level_db": -90.0, "target_db": -70.0, "gain_db": 20.0, "cut_here": True}],
                "tone": [{"name": "sub", "delta_db": 3.0, "target_db": 0, "cut_here": False},
                         {"name": "air", "delta_db": 9.0, "target_db": 0, "cut_here": True}]}
    cj, rep2 = os.path.join(tmp, "cmp.json"), os.path.join(tmp, "report2.md")
    json.dump(cmp_json, open(cj, "w"))

    def report(*extra):
        rc, _, err = run(accept_tool, o1, "--reference", "/ref/hand.mp3", "--write-report", "--report", rep2,
                         "--compare", cj, "--overwrite", *extra)
        check(rc == 0, "compare report written: " + err)
        return open(rep2).read()
    # A = hand (default): band gain_db is A-B = hand minus rack; tone delta_db is B-A = rack minus hand.
    txt = report()
    check("- band 40 Hz: +4.00 dB (hand minus rack)" in txt and "- tone sub: +3.00 dB (rack minus hand)" in txt,
          "A = hand: band hand-minus-rack, tone rack-minus-hand: " + txt)
    check("NOT within tolerance" in txt and "-11.5" in txt and "A = hand target, B = rack" in txt
          and "not judged here" in txt and "63 Hz" not in txt and "tone air" not in txt and "air" not in txt.split("Tone sub")[1],
          "cut_here entries skipped, scalars not judged, order row follows the flag: " + txt)
    check("| Spectrum, mean abs delta (2 bands) | 2.25 dB |" in txt, "mean over the two judged bands only: " + txt)
    # A = rack: both labels flip.
    txt = report("--a-is", "rack")
    check("- band 40 Hz: +4.00 dB (rack minus hand)" in txt and "- tone sub: +3.00 dB (hand minus rack)" in txt
          and "A = rack target, B = hand" in txt, "A = rack flips both labels: " + txt)
    cmp_json["bands"][0]["gain_db"] = 0.5
    cmp_json["tone"][0]["delta_db"] = 0.5
    json.dump(cmp_json, open(cj, "w"))
    txt = report()
    check("Result: no spectrum or tone band out of tolerance; the whole is NOT judged here" in txt
          and "within tolerance\"" not in txt.split("Result:")[1].split("\n")[0].replace('Pass is reported as "within tolerance", never "same"', ""),
          "never prints a pass for the whole: " + txt)
    rc, out, _ = run(accept_tool, o1, "--reference", "/ref/hand.mp3")
    check("compare /ref/hand.mp3 " in out and "--targets" not in out, "hand bounce is A in the printed compare")

    # Acceptance script: prints, writes only on request, never overwrites.
    rep = os.path.join(tmp, "report.md")
    rc, out, _ = run(accept_tool, o1, "--reference", "/ref/hand.mp3", "--roles", roles)
    check(rc == 0 and "finisher-learn" in out and "render.subset" in out and "stem for kick" in out
          and "sonora-analyze compare" in out and "bounce.mix" in out and "rack-loud-solve.py" in out and "rack-role-levels.py" in out and not os.path.exists(rep),
          "prints the commands, writes nothing")
    rc, _, _ = run(accept_tool, o1, "--reference", "/ref/hand.mp3", "--write-report", "--report", rep)
    check(rc == 0 and "+-0.5 LU" in open(rep).read() and "Level balance (tools/rack-role-levels.py)" in open(rep).read(),
          "report skeleton written on request, with the level-balance line")
    rc, _, err = run(accept_tool, o1, "--reference", "/ref/hand.mp3", "--write-report", "--report", rep)
    check(rc == 2 and "not overwritten" in err, "report never overwritten")
print("ok")
