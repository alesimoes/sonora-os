# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/rack_mix_reference.py through tools/build-rack-session.py
--mix-reference (plan finisher.role_rack 11g), on a synthetic backup and
synthetic reference sessions made here: no real audio, name or path.
Usage: test_rack_mix_reference.py BUILD_TOOL
"""
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import zipfile

build_tool = sys.argv[1]
sys.path.insert(0, os.path.dirname(os.path.abspath(build_tool)))
import rack_mix_reference as rmr  # noqa: E402

# sha256 of the session file the builder wrote for this fixture BEFORE the
# mix-reference change (same synthetic backup, roles and data); the flag off
# must keep it byte for byte.
BASELINE_SHA = "0d707d193137efcc7689fd644c517d650f3477829e599b245bb6a86d0085dcb1"


def check(cond, what):
    if not cond:
        print("FAIL: " + what)
        sys.exit(1)


def run(*args):
    p = subprocess.run([sys.executable, "-I", build_tool, *args], capture_output=True)
    return p.returncode, p.stdout.decode(), p.stderr.decode()


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def region(rid, src):
    return {"id": rid, "name": "r", "position": 0, "length": 100, "source": [{"id": src, "channel": 0}],
            "source_offset": 0, "gain_db": 0.0, "mute": False,
            "fade_in": {"length": 0, "shape": "linear"}, "fade_out": {"length": 0, "shape": "linear"}}


def track(tid, name, pan, src, mute=False, solo=False, lane=None, out=9000, reg=None):
    auto = [{"param": "volume", "points": lane}] if lane else []
    return {"id": tid, "kind": "audio", "name": name, "colour": 0, "channels": 1, "input": [0], "monitor": "auto",
            "gain_db": -3.5, "pan": pan, "mute": mute, "solo": solo, "solo_safe": False, "track_punch": True,
            "active_playlist": tid + 1, "inserts": [], "sends": [], "output": out, "automation_mode": "read",
            "automation": auto,
            "playlists": [{"id": tid + 1, "name": "Main", "regions": [dict(region(tid + 2, src), **(reg or {}))]}]}


def source(sid, path):
    return {"id": sid, "path": path, "channels": 1, "length": 100, "format": "int24", "time_reference": 0,
            "umid": "0" * 64, "kind": "imported"}


def bus(bid, name, out, lane=None):
    return {"id": bid, "name": name, "output": out, "automation": [{"param": "volume", "points": lane}] if lane else []}


def session(tracks, sources, buses, rate=48000):
    return {"sonora_session": 37, "written_by": "t", "save_generation": 9, "name": "fx", "sample_rate": rate,
            "audio_format": "int24", "timecode": {"origin": 0, "fps": "30"},
            "tempo": [{"at": 0, "bpm": 120.0, "meter": [4, 4]}], "transport": {},
            "monitor_bus": {"outputs": [0, 1], "gain_db": 0.0, "inserts": []}, "sources": sources,
            "midi_sources": [], "tracks": tracks, "buses": buses, "groups": [], "folders": [], "markers": [],
            "session_id": "x", "left_takes": [], "click": {}}


FILES = ("gl", "gr", "va", "vb", "harm", "tr")


def make_backup(path):
    srcs = [source(i + 1, "Audio Files/%s.wav" % n) for i, n in enumerate(FILES[:4])] + [source(5, "Audio Files/harm.wav")]
    tr = [track(100, "Guit L", 1.0, 1, lane=[[0, -9.0]]), track(200, "Guit R", -1.0, 2),
          track(300, "Voz A", 0.0, 3, lane=[[0, -9.0]]), track(400, "Voz B", 0.0, 4)]
    doc = session(tr, srcs[:4], [{"id": 9000, "name": "Hand", "inserts": []}])
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("fx/fx.sonora", json.dumps(doc))
        for n in FILES:
            z.writestr("fx/Audio Files/%s.wav" % n, n.encode() * 10)


def make_reference(path, guitar_lane=True, lane_pts=None, rate=48000, harm_reg=None, extra=(), own=None):
    tr = [track(10, "Guit L", -1.0, 1, mute=True, out=50), track(11, "Guit R", 1.0, 2, mute=True, out=50),
          track(12, "Voz A", 0.25, 3, lane=own or [[0, 0.0], [48000, 2.0]], out=60),
          track(13, "Voz B", -0.25, 4, solo=True, out=60),
          track(14, "Voz Harm up", 0.4, 5, out=60, reg=harm_reg), track(15, "Voz Harm down", -0.4, 6, out=60),
          track(16, "Only Ref", 0.0, 7, mute=True, out=60)]
    tr += list(extra)
    if guitar_lane:
        tr.append(track(17, "Gtr Base Match", 0.0, 8, lane=[[0, 1.0], [96000, 3.0]], out=70))
    srcs = [source(i, "Audio Files/%s.wav" % n) for i, n in
            [(1, "gl"), (2, "gr"), (3, "va"), (4, "vb"), (5, "harm"), (6, "missing"), (7, "x"), (8, "gtr"), (9, "tr")]]
    bs = [bus(50, "Guit", 70), bus(60, "Vozes", 70, lane_pts or [[24000, 1.0], [96000, 3.0]]), bus(70, "Main", 0)]
    json.dump(session(tr, srcs, bs, rate), open(path, "w"))


def make_data(d):
    os.makedirs(d)
    ids = ["role_guitar_base", "role_vocal_lead", "role_vocal_backs", "role_guitar_bus", "role_vocal_bus", "role_snare", "role_drum_bus"]
    json.dump({"profiles": [{"id": i} for i in ids]}, open(os.path.join(d, "profiles_track.json"), "w"))
    json.dump({"profiles": [{"id": "balanced"}, {"id": "dense", "modern": {}}]}, open(os.path.join(d, "profiles_master.json"), "w"))


def points(t):
    return [a["points"] for a in t["automation"] if a["param"] == "volume"]


def near(a, b):
    return abs(a - b) < 1e-5


with tempfile.TemporaryDirectory() as tmp:
    zp, data, ref = os.path.join(tmp, "b.zip"), os.path.join(tmp, "data"), os.path.join(tmp, "ref.sonora")
    make_backup(zp)
    make_data(data)
    make_reference(ref)
    roles = os.path.join(tmp, "roles.json")
    json.dump({"Guit L": "guitar_base", "Guit R": "guitar_base", "Voz A": "vocal_lead", "Voz B": "vocal_backs"},
              open(roles, "w"))
    base = ["--backup", zp, "--roles", roles, "--data", data]

    def build(name, *extra):
        out = os.path.join(tmp, name, "s")
        os.makedirs(os.path.dirname(out))
        rc, so, err = run(*base, "--out", out, *extra)
        check(rc == 0, "build %s: %s" % (name, err))
        return json.load(open(os.path.join(out, "s.sonora"))), so, out

    # Without the flag: the baseline bytes, and --help documents the option.
    plain, _, pdir = build("plain")
    check(sha(os.path.join(pdir, "s.sonora")) == BASELINE_SHA, "no flag: byte-identical to the pre-change builder, got " + sha(os.path.join(pdir, "s.sonora")))
    check("--mix-reference" in run("--help")[1], "--help documents --mix-reference")

    refsha = sha(ref)
    mtime = os.stat(ref).st_mtime_ns
    os.chmod(ref, 0o444)
    s, out, odir = build("mixref", "--mix-reference", ref)
    check(sha(ref) == refsha and os.stat(ref).st_mtime_ns == mtime, "reference read-only: bytes and mtime unchanged")
    T = {t["name"]: t for t in s["tracks"]}
    check([T[n]["pan"] for n in ("Guit L", "Guit R")] == [-1.0, 1.0], "guitar pans from the reference")
    check(T["Voz A"]["pan"] == 0.25 and T["Voz B"]["pan"] == -0.25, "pan copied as is")
    check(not any(t["mute"] or t["solo"] for t in s["tracks"]), "mute and solo not copied")
    check("reference mutes ignored: Guit L, Guit R, Voz B (solo)" in out, "report lists ignored mutes: " + out)
    # Voz A: own lane + the Vozes bus on the union of times (0, 24000, 48000, 96000).
    pa = points(T["Voz A"])[0]
    want = [[0, 1.0], [24000, 2.0], [48000, 3.666667], [96000, 5.0]]
    check([p[0] for p in pa] == [w[0] for w in want] and all(near(p[1], w[1]) for p, w in zip(pa, want)),
          "bus lane folded point-wise on the union of times: %r" % pa)
    pb = points(T["Voz B"])[0]
    check(pb == [[24000, 1.0], [96000, 3.0]], "bus-only lane folded into a member without its own: %r" % pb)
    check(len(points(T["Voz A"])) == 1, "one volume lane per track")
    # Guitar lane replaces the backup lane on both guitar_base tracks.
    check(points(T["Guit L"]) == points(T["Guit R"]) == [[[0, 1.0], [96000, 3.0]]], "guitar lane replaces: %r" % points(T["Guit L"]))
    # Extra tracks: the one with audio in the zip is added, the other skipped.
    check("Voz Harm up" in T and "Voz Harm down" not in T and "Only Ref" not in T, "extra track only when in the backup")
    check("not in backup: Voz Harm down" in out and "Gtr Base Match" in out.split("skipped:")[1], "skips reported: " + out)
    h = T["Voz Harm up"]
    check(h["pan"] == 0.4 and [i["plugin"]["name"] for i in h["inserts"]] == ["AS Track Finisher (mono)"], "extra: pan + one Finisher")
    p = {x["key"]: x["value"] for x in h["inserts"][0]["params"]}
    check(p["role"] == 3.0, "extra role is vocal_backs: %r" % p)
    check(sorted(x["path"] for x in s["sources"]) == ["Audio Files/gl.wav", "Audio Files/gr.wav", "Audio Files/harm.wav",
                                                      "Audio Files/va.wav", "Audio Files/vb.wav"], "sources")
    check(os.path.isfile(os.path.join(odir, "Audio Files", "harm.wav")), "extra audio copied from the zip")
    check([b["name"] for b in s["buses"]] == [b["name"] for b in plain["buses"]], "no bus added by the reference")
    rc, co, _ = run("--check", odir)
    check(rc == 0 and "gate ok" in co and "buses" in co, "--check passes")
    again, _, adir = build("mixref2", "--mix-reference", ref)
    check(sha(os.path.join(adir, "s.sonora")) == sha(os.path.join(odir, "s.sonora")), "same inputs, same bytes")
    flat = []

    def walk(o):
        if isinstance(o, dict):
            if isinstance(o.get("id"), int) and ("slot" in o or "name" in o):
                flat.append(o["id"])
            [walk(v) for v in o.values()]
        elif isinstance(o, list):
            [walk(v) for v in o]
    walk(s)
    check(len(flat) == len(set(flat)), "ids unique with the extra track")

    # Lanes none: pan only; backup lanes untouched.
    n, _, _ = build("none", "--mix-reference", ref, "--mix-reference-lanes", "none")
    N = {t["name"]: t for t in n["tracks"]}
    check(N["Guit L"]["pan"] == -1.0 and points(N["Guit L"]) == points(plain["tracks"][0]) and
          points(N["Voz A"]) == [[[0, -9.0]]], "lanes none keeps the builder's lanes")

    # No guitar lane in the reference: the builder's lanes stay and the report says so.
    ref2 = os.path.join(tmp, "ref2.sonora")
    make_reference(ref2, guitar_lane=False)
    g, out2, _ = build("noguit", "--mix-reference", ref2)
    check(points({t["name"]: t for t in g["tracks"]}["Guit L"]) == [[[0, -9.0]]] and "no Gtr Base Match lane" in out2,
          "guitar lane kept when absent: " + out2)

    # Different sample rates (ref 96000, backup 48000): lanes and the extra's regions follow the backup's rate.
    ref96 = os.path.join(tmp, "ref96.sonora")
    make_reference(ref96, rate=96000, harm_reg={"position": 2000, "length": 60, "source_offset": 40,
                                                "fade_in": {"length": 10, "shape": "linear"}})
    r96, _, _ = build("rate", "--mix-reference", ref96)
    R96 = {t["name"]: t for t in r96["tracks"]}
    check([p[0] for p in points(R96["Voz A"])[0]] == [0, 12000, 24000, 48000], "lane times rescaled to the backup rate: %r" % points(R96["Voz A"]))
    hr = R96["Voz Harm up"]["playlists"][0]["regions"][0]
    check((hr["position"], hr["length"], hr["source_offset"], hr["fade_in"]["length"]) == (1000, 30, 20, 5), "extra region rescaled: %r" % hr)

    # Non-integer ratio (44100 reference, 48000 backup): the region ends inside the rescaled source.
    ref44 = os.path.join(tmp, "ref44.sonora")
    reg = {"source_offset": 6, "length": 6, "position": 7, "fade_in": {"length": 3, "shape": "linear"},
           "fade_out": {"length": 3, "shape": "linear"}}
    make_reference(ref44, rate=44100, harm_reg=reg)
    d44 = json.load(open(ref44))
    for sc in d44["sources"]:
        sc["length"] = 12  # the region plays to the end of its source
    json.dump(d44, open(ref44, "w"))
    r44, _, _ = build("rate44", "--mix-reference", ref44)
    slen = {x["id"]: x["length"] for x in r44["sources"]}
    for r in {t["name"]: t for t in r44["tracks"]}["Voz Harm up"]["playlists"][0]["regions"]:
        sl = min(slen[x["id"]] for x in r["source"])
        check(r["source_offset"] + r["length"] <= sl, "region inside its source after rescale: %r (source %d)" % (r, sl))
        check(r["fade_in"]["length"] + r["fade_out"]["length"] <= r["length"], "fades fit the region: %r" % r)
    check(slen[[x["id"] for x in r44["sources"] if x["path"].endswith("harm.wav")][0]] == 13, "source length rescaled (12 -> 13)")

    # A reference without a usable sample rate is an error line.
    d44["sample_rate"] = 0
    json.dump(d44, open(ref44, "w"))
    rc, _, err = run(*base, "--out", os.path.join(tmp, "badrate"), "--mix-reference", ref44)
    check(rc == 2 and err.startswith("error:") and "Traceback" not in err, "sample_rate 0: error line: " + err)

    # CX.Tratada is a snare extra when its audio is in the backup.
    snare_ref = os.path.join(tmp, "snare.sonora")
    make_reference(snare_ref, extra=[track(20, "CX.Tratada", 0.0, 9, out=60)])
    sn, _, _ = build("snare", "--mix-reference", snare_ref)
    cx = {t["name"]: t for t in sn["tracks"]}["CX.Tratada"]
    check({x["key"]: x["value"] for x in cx["inserts"][0]["params"]}["role"] == 6.0, "CX.Tratada gets the snare role")

    # Steps survive the fold; values are clamped to the format and counted per track.
    step = [[0, 0.0], [100, 0.0], [100, 6.0], [200, 6.0]]
    ref_step = os.path.join(tmp, "step.sonora")
    make_reference(ref_step, own=[[0, -165.0], [100, 0.0], [100, 25.0], [200, 25.0]], lane_pts=[[0, 0.0]])
    st, so, _ = build("step", "--mix-reference", ref_step)
    pv = points({t["name"]: t for t in st["tracks"]}["Voz A"])[0]
    check(pv == [[0, -144.0], [100, 0.0], [100, 24.0], [200, 24.0]], "step kept and clamped: %r" % pv)
    check("clamped to -144..24 dB: Voz A=3" in so, "clamped count reported per track: " + so)
    check("static gain_db" in so and "static gain_db" in run("--help")[1], "gain_db not copied is said in the report and --help")

    # A malformed reference is an error line, not a traceback; duplicate names and a missing guitar track are reported.
    bad = os.path.join(tmp, "bad.sonora")
    open(bad, "w").write("{not json")
    rc, _, err = run(*base, "--out", os.path.join(tmp, "badout"), "--mix-reference", bad)
    check(rc == 2 and err.startswith("error:") and "Traceback" not in err, "malformed reference: error line: " + err)
    json.dump({"tracks": [{"name": "Voz A", "kind": "audio"}], "buses": []}, open(bad, "w"))
    rc, _, err = run(*base, "--out", os.path.join(tmp, "badout2"), "--mix-reference", bad)
    check(rc == 2 and err.startswith("error:") and "Traceback" not in err, "reference missing fields: error line: " + err)
    dref = os.path.join(tmp, "dup.sonora")
    make_reference(dref, extra=[track(30, "Voz B", 0.9, 4, out=60)])
    dd, dout, _ = build("dup", "--mix-reference", dref)
    check("duplicate name in the reference, not matched: Voz B" in dout, "duplicate names reported: " + dout)
    check({t["name"]: t for t in dd["tracks"]}["Voz B"]["pan"] == 0.0, "a duplicate-named track is not matched")
    gref = os.path.join(tmp, "gref.sonora")
    make_reference(gref)
    d = json.load(open(gref))
    d["tracks"] = [t for t in d["tracks"] if t["name"] != "Guit R"]
    json.dump(d, open(gref, "w"))
    gg, gout, _ = build("gmiss", "--mix-reference", gref)
    check("guitar_base track Guit R is not in the reference: it keeps its own lane" in gout, "missing guitar track reported: " + gout)

    # Folder reference works the same and is read through its one .sonora.
    fold_dir = os.path.join(tmp, "refdir")
    os.makedirs(fold_dir)
    make_reference(os.path.join(fold_dir, "r.sonora"))
    f, _, _ = build("folder", "--mix-reference", fold_dir)
    check(f["tracks"] == s["tracks"], "folder reference equals file reference")

# Unit: interpolation, the union fold, and the 256-point cap with 0.05 dB thinning.
check(near(rmr.value_at([[0, 0.0], [10, 10.0]], 5), 5.0) and rmr.value_at([[5, 1.0], [9, 2.0]], 0) == 1.0
      and rmr.value_at([[5, 1.0], [9, 2.0]], 99) == 2.0, "linear inside, held outside")
line = [[i * 10, i * 0.001] for i in range(400)]  # 0.001 dB per step: collinear, thins to the endpoints
pts, forced = rmr.thin(line)
check(len(pts) == 2 and forced == 0.0 and pts[0] == line[0] and pts[-1] == line[-1], "under 0.05 dB thins, endpoints kept")
zig = [[i * 10, (i % 2) * 1.0] for i in range(400)]  # every point matters: 1 dB
pts, forced = rmr.thin(zig)
check(len(pts) == 256 and forced >= 0.05 and pts[0] == zig[0] and pts[-1] == zig[-1], "cap 256 reported: %d %r" % (len(pts), forced))
mid = [[i * 10, 0.0 if i % 2 else 0.04] for i in range(300)]  # 0.04 dB wiggle: all under tolerance
check(len(rmr.thin(mid)[0]) < 256 and rmr.thin(mid)[1] == 0.0, "wiggle under 0.05 dB removed first")
# Unit: a step keeps both points through the fold and through thinning; under the cap nothing is thinned.
fs, cl = rmr.fold([[[0, 0.0], [100, 0.0], [100, 6.0], [200, 6.0]]])
check(fs == [[0, 0.0], [100, 0.0], [100, 6.0], [200, 6.0]] and cl == 0, "fold keeps a step: %r" % fs)
fs, _ = rmr.fold([[[0, 0.0], [100, 0.0], [100, 6.0]], [[50, 1.0], [150, 3.0]]])
check([p for p in fs if p[0] == 100] == [[100, 2.0], [100, 8.0]], "both sides of a step under another lane: %r" % fs)
three = [[0, 0.0], [1, 0.0], [2, 0.0]]
check(rmr.thin(three)[0] == three, "under the cap nothing is thinned, not even collinear points")
stepped = [[i * 10, 0.0] for i in range(300)] + [[3000, 0.0], [3000, 5.0]] + [[3010 + i, 5.0] for i in range(10)]
tp, _ = rmr.thin(stepped)
check([3000, 0.0] in tp and [3000, 5.0] in tp and len(tp) < 256, "thinning keeps both points of a step")
check(rmr.fold([[[0, -165.467], [10, 25.0]]]) == ([[0, -144.0], [10, 24.0]], 2), "fold clamps to -144..24 and counts")
print("ok")
