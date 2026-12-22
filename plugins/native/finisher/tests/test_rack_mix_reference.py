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


def track(tid, name, pan, src, mute=False, solo=False, lane=None, out=9000):
    auto = [{"param": "volume", "points": lane}] if lane else []
    return {"id": tid, "kind": "audio", "name": name, "colour": 0, "channels": 1, "input": [0], "monitor": "auto",
            "gain_db": -3.5, "pan": pan, "mute": mute, "solo": solo, "solo_safe": False, "track_punch": True,
            "active_playlist": tid + 1, "inserts": [], "sends": [], "output": out, "automation_mode": "read",
            "automation": auto, "playlists": [{"id": tid + 1, "name": "Main", "regions": [region(tid + 2, src)]}]}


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


FILES = ("gl", "gr", "va", "vb", "harm")


def make_backup(path):
    srcs = [source(i + 1, "Audio Files/%s.wav" % n) for i, n in enumerate(FILES[:4])] + [source(5, "Audio Files/harm.wav")]
    tr = [track(100, "Guit L", 1.0, 1, lane=[[0, -9.0]]), track(200, "Guit R", -1.0, 2),
          track(300, "Voz A", 0.0, 3, lane=[[0, -9.0]]), track(400, "Voz B", 0.0, 4)]
    doc = session(tr, srcs[:4], [{"id": 9000, "name": "Hand", "inserts": []}])
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("fx/fx.sonora", json.dumps(doc))
        for n in FILES:
            z.writestr("fx/Audio Files/%s.wav" % n, n.encode() * 10)


def make_reference(path, guitar_lane=True, lane_pts=None):
    tr = [track(10, "Guit L", -1.0, 1, mute=True, out=50), track(11, "Guit R", 1.0, 2, mute=True, out=50),
          track(12, "Voz A", 0.25, 3, lane=[[0, 0.0], [48000, 2.0]], out=60),
          track(13, "Voz B", -0.25, 4, solo=True, out=60),
          track(14, "Voz Harm up", 0.4, 5, out=60), track(15, "Voz Harm down", -0.4, 6, out=60),
          track(16, "Only Ref", 0.0, 7, mute=True, out=60)]
    if guitar_lane:
        tr.append(track(17, "Gtr Base Match", 0.0, 8, lane=[[0, 1.0], [96000, 3.0]], out=70))
    srcs = [source(i, "Audio Files/%s.wav" % n) for i, n in
            [(1, "gl"), (2, "gr"), (3, "va"), (4, "vb"), (5, "harm"), (6, "missing"), (7, "x"), (8, "gtr")]]
    bs = [bus(50, "Guit", 70), bus(60, "Vozes", 70, lane_pts or [[24000, 1.0], [96000, 3.0]]), bus(70, "Main", 0)]
    json.dump(session(tr, srcs, bs), open(path, "w"))


def make_data(d):
    os.makedirs(d)
    ids = ["role_guitar_base", "role_vocal_lead", "role_vocal_backs", "role_guitar_bus", "role_vocal_bus"]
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
print("ok")
