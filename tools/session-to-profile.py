#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draft a Modern role profile (schema 2) from one strip of a session.

Plan finisher.role_rack C2/C3, ADR-0356 sections 11.2 and 11.4. Reads a
session file (brain/specs/session-format.md), takes one strip (a track or a
bus, by name) plus the buses named with --bus (the strip's role chain), and
writes the profile data the Track Finisher's Modern seed reads:

  * every EQ insert of the chain is folded: filters become corners (`hpf_hz`,
    `band_hz`, `cut` bands: a "cut here" band is a corner, never a gain);
    broad moves (Q < 4 or shelves) become generic taste bells, merged into a
    net entry where bells within 1/6 octave stack; narrow moves (Q >= 4 and
    |gain| >= 4 dB) and automated bands become `recording` entries (notches
    for cuts), with their automation lane named;
  * at most 12 taste entries; the rest is listed under `report.overflow`,
    never dropped silently;
  * the strip's sends to buses become paths: a chain that matches a
    catalogue kind (plugins/native/finisher path_kinds) is emitted as
    {"kind": ...}; any other is listed in `report.unmatched_paths` with its
    full stage list for a new catalogue kind. Muted sends or buses are listed
    under `report.disabled_paths`;
  * `cpu` is "gated" until tests/bench_paths.cpp has measured the profile
    (ADR-0011 section 3.5): a new profile never ships paths unmeasured.

Deterministic: same session and options, same bytes. No name from the
session is copied (the strip is selected by name, the output carries only a
hash of the session bytes), so a profile cannot carry an artist, band or
track name. The reference measurement (a render of the raw strip) is the
layer-1 report's job (plugins/analyze); pass it with --reference and it is
recorded by hash, never typed.
"""
import argparse
import hashlib
import json
import math
import sys

VERSION = 1
GRID = [20.0 * 2.0 ** (i / 6.0) for i in range(60) if 20.0 * 2.0 ** (i / 6.0) <= 20000.0]
TARGET_HZ = [80, 150, 300, 1000, 3000, 6000, 10000, 16000]
TARGET_CLIP_DB = 12.0
MAX_TASTE = 12
ROLE_BELLS = 4
SUB_HZ = 60.0
SLOPE_ORDER = [1, 2, 3, 4, 6, 8]  # AS EQ's 6..48 dB/oct

PLUGINS = {
    "EQ": "org.sonora.eq", "Compressor": "org.sonora.compressor", "Saturator": "org.sonora.saturator",
    "Transient": "org.sonora.transient", "Gate": "org.sonora.gate", "De-esser": "org.sonora.deesser",
    "Reverb": "org.sonora.reverb", "Bass Mono": "org.sonora.bass_mono", "Stereo Lock": "org.sonora.stereo_lock",
    "Multiband": "org.sonora.multiband", "Utility": "org.sonora.utility", "Neural Tube": "org.sonora.tubeneural",
}
# Hand chains of the catalogue's kinds (kind order in the chain; consecutive
# EQ inserts count once per insert). Compressor ratio tells voice/snare/drum
# smash and punch apart when the role allows several.
SIGNATURES = {
    "voice_smash": ["compressor", "eq"], "snare_punch": ["compressor", "eq"],
    "bass_sub": ["utility", "multiband", "saturator"],
    "guitar_sub": ["saturator", "eq", "eq", "compressor", "bass_mono"],
    "guitar_punch": ["tubeneural", "transient"], "bass_grit": ["eq", "tubeneural", "compressor"],
    "drum_smash": ["compressor", "saturator", "eq", "reverb"],
    "guitar_presence": ["multiband", "eq", "reverb"], "snare_verb": ["eq", "compressor", "reverb"],
    "guitar_body": ["eq"],
}


def short(name):
    for prefix in ("AS ", "Sonora "):
        if name.startswith(prefix):
            return name[len(prefix):]
    return name


def r3(x):
    return round(float(x), 3)


# ---- the EQ's own response, analytic (RBJ cookbook; Butterworth passes) ----

def bell_db(f, f0, g, q):
    a = 10 ** (g / 40.0)
    w0 = 2 * math.pi * f0 / 48000.0
    al = math.sin(w0) / (2 * q)
    return biquad_db(f, [1 + al * a, -2 * math.cos(w0), 1 - al * a], [1 + al / a, -2 * math.cos(w0), 1 - al / a])


def shelf_db(f, f0, g, q, high):
    a = 10 ** (g / 40.0)
    w0 = 2 * math.pi * f0 / 48000.0
    c, s = math.cos(w0), math.sin(w0)
    al = s / (2 * q)
    r = 2 * math.sqrt(a) * al
    if high:
        b = [a * ((a + 1) + (a - 1) * c + r), -2 * a * ((a - 1) + (a + 1) * c), a * ((a + 1) + (a - 1) * c - r)]
        d = [(a + 1) - (a - 1) * c + r, 2 * ((a - 1) - (a + 1) * c), (a + 1) - (a - 1) * c - r]
    else:
        b = [a * ((a + 1) - (a - 1) * c + r), 2 * a * ((a - 1) - (a + 1) * c), a * ((a + 1) - (a - 1) * c - r)]
        d = [(a + 1) + (a - 1) * c + r, -2 * ((a - 1) + (a + 1) * c), (a + 1) + (a - 1) * c - r]
    return biquad_db(f, b, d)


def biquad_db(f, b, a):
    z = complex(math.cos(2 * math.pi * f / 48000.0), -math.sin(2 * math.pi * f / 48000.0))
    num = b[0] + b[1] * z + b[2] * z * z
    den = a[0] + a[1] * z + a[2] * z * z
    return 20 * math.log10(max(abs(num / den), 1e-9))


# ---- reading the session ----

def params_of(insert):
    return {p["key"]: float(p["value"]) for p in insert.get("params", [])}


def chain_of(strip):
    ins = [i for i in strip.get("inserts", []) if i.get("active", True) and not i.get("bypass", False)]
    return sorted(ins, key=lambda i: i.get("slot", 0))


def eq_bands(insert, lanes):
    """The active bands of one AS EQ insert as dicts (type, hz, gain, q, lane)."""
    p = params_of(insert)
    get = lambda k, d: p.get(k, d)
    bands = []
    for kind, high in (("low_shelf", False), ("high_shelf", True)):
        if get(kind + "_on", 1.0) > 0.5 and get(kind + "_gain", 0.0) != 0.0:
            bands.append({"type": "shelf", "high": high, "hz": get(kind + "_freq", 10000.0 if high else 100.0),
                          "gain": get(kind + "_gain", 0.0), "q": get(kind + "_q", 0.7071), "keys": [kind + "_gain"]})
    for n, fd in ((1, 250.0), (2, 1000.0), (3, 3000.0), (4, 8000.0)):
        k = "bell%d" % n
        if get(k + "_on", 1.0) > 0.5 and get(k + "_gain", 0.0) != 0.0:
            bands.append({"type": "bell", "hz": get(k + "_freq", fd), "gain": get(k + "_gain", 0.0),
                          "q": get(k + "_q", 1.0), "keys": [k + "_gain", k + "_freq"]})
    for key in ("hpf", "lpf"):
        if get(key + "_on", 0.0) > 0.5:
            slope = int(round(get(key + "_slope", 1.0)))
            bands.append({"type": key, "hz": get(key + "_freq", 80.0 if key == "hpf" else 18000.0),
                          "order": SLOPE_ORDER[max(0, min(5, slope))], "gain": 0.0, "q": 0.0, "keys": []})
    for b in bands:
        b["lane"] = any(l.get("insert") == insert.get("id") and l.get("key") in b["keys"] for l in lanes)
    return bands


def response_db(bands, f):
    total = 0.0
    for b in bands:
        if b["type"] == "bell":
            total += bell_db(f, b["hz"], b["gain"], b["q"])
        elif b["type"] == "shelf":
            total += shelf_db(f, b["hz"], b["gain"], b["q"], b["high"])
        else:
            x = (f / b["hz"]) ** (2 * b["order"])
            m = x / (1 + x) if b["type"] == "hpf" else 1 / (1 + x)
            total += 10 * math.log10(max(m, 1e-12))
    return total


# ---- folding (plan C2, C3) ----

def is_recording(b):
    return b["lane"] or (b["type"] == "bell" and b["q"] >= 4.0 and abs(b["gain"]) >= 4.0)


def merge_stacks(bells):
    """Bells within 1/6 octave of each other become one net entry."""
    bells = sorted(bells, key=lambda b: (b["hz"], b["gain"]))
    out, cancelled = [], []
    for b in bells:
        if out and b["hz"] / out[-1]["hz"] <= 2 ** (1 / 6.0) and not out[-1]["lane"] and not b["lane"]:
            g = out[-1]
            w = abs(g["gain"]) + abs(b["gain"])
            g["hz"] = (g["hz"] * abs(g["gain"]) + b["hz"] * abs(b["gain"])) / w if w else g["hz"]
            g["gain"] += b["gain"]
            g["q"] = min(g["q"], b["q"])
            g["stack"] += 1
        else:
            out.append(dict(b, stack=1))
    kept = []
    for g in out:
        if abs(g["gain"]) < 0.25:
            cancelled.append(g)
        else:
            kept.append(g)
    return kept, cancelled


def entry(kind, hz, gain, q, origin, lane=None):
    e = {"kind": kind, "hz": r3(hz), "gain_db": r3(gain), "q": r3(q), "origin": origin}
    if lane:
        e["lane"] = lane
    return e


def fold(bands):
    filters = [b for b in bands if b["type"] in ("hpf", "lpf")]
    hpf = max([b["hz"] for b in filters if b["type"] == "hpf"] or [0.0])
    lpf = min([b["hz"] for b in filters if b["type"] == "lpf"] or [0.0])
    moves = [b for b in bands if b["type"] in ("bell", "shelf")]
    recording = [b for b in moves if is_recording(b)]
    broad_bells = [b for b in moves if not is_recording(b) and b["type"] == "bell"]
    shelves = [b for b in moves if not is_recording(b) and b["type"] == "shelf"]
    net_bells, cancelled = merge_stacks(broad_bells)
    taste = []
    broad = sorted(net_bells + shelves, key=lambda b: (-abs(b["gain"]), b["hz"]))
    # C2: the tonal stage is the target (it absorbs the broad moves) plus at
    # most four role bells; the four largest broad moves are the bells, the
    # rest of them live in the target only, so nothing is applied twice.
    for b in broad[:ROLE_BELLS]:
        if b["type"] == "shelf":
            taste.append(entry("high_shelf" if b["high"] else "low_shelf", b["hz"], b["gain"], b["q"], "generic"))
        else:
            taste.append(entry("bell", b["hz"], b["gain"], b["q"], "generic"))
    rec = []
    for i, b in enumerate(sorted(recording, key=lambda b: (b["hz"], b["gain"]))):
        kind = "notch" if (b["gain"] < 0 and b["q"] >= 4.0) else ("bell" if b["type"] == "bell" else
                                                                  ("high_shelf" if b["high"] else "low_shelf"))
        rec.append(entry(kind, b["hz"], b["gain"], b["q"], "recording", ("taste_%d" % (i + 1)) if b["lane"] else None))
    return hpf, lpf, taste, rec, cancelled, broad[ROLE_BELLS:], len(moves)


def target_curve(rest, cut):
    pts = []
    for hz in TARGET_HZ:
        db = max(-TARGET_CLIP_DB, min(TARGET_CLIP_DB, response_db(rest, hz)))
        if any(lo <= hz <= hi for lo, hi in cut) and db > 0.0:
            db = 0.0  # a cut band is a corner, never a boost
        pts.append(r3(db))
    return pts


# ---- paths ----

def stage_of(insert):
    name = short(insert.get("plugin", {}).get("name", ""))
    return PLUGINS.get(name), name, params_of(insert)


def match_kind(stages, allow):
    kinds = [s[0].split(".")[-1] for s in stages if s[0]]
    if len(kinds) != len(stages):
        return None
    ratio = next((s[2].get("ratio") for s in stages if s[0] == "org.sonora.compressor"), None)
    hits = [k for k, sig in SIGNATURES.items() if sig == kinds and (not allow or k in allow)]
    if len(hits) > 1 and ratio is not None:
        hits = [k for k in hits if (k.endswith("_smash") and ratio >= 8) or not k.endswith("_smash")] or hits
    if allow:
        hits.sort(key=lambda k: allow.index(k))
    return hits[0] if hits else None


def paths_of(strip, buses_by_id, allow):
    paths, unmatched, disabled = [], [], []
    for n, send in enumerate(sorted(strip.get("sends", []), key=lambda s: s.get("slot", 0))):
        bus = buses_by_id.get(send.get("bus"))
        if bus is None:
            continue
        label = "send_%d" % (n + 1)
        if send.get("mute") or bus.get("mute"):
            disabled.append(label)
            continue
        stages = [stage_of(i) for i in chain_of(bus)]
        level = r3(bus.get("gain_db", 0.0) + send.get("level_db", 0.0))
        kind = match_kind(stages, allow)
        if kind:
            paths.append({"kind": kind, "level_db": level})
        else:
            unmatched.append({"id": label, "level_db": level,
                              "stages": [{"kind": s[0] or "unknown:" + s[1], "params": {k: r3(v) for k, v in sorted(s[2].items())}}
                                         for s in stages]})
    return paths, unmatched, disabled


# ---- the profile ----

def build(session, raw, args):
    tracks = {s["name"]: s for s in session.get("tracks", [])}
    buses = {s["name"]: s for s in session.get("buses", [])}
    named = dict(buses)
    named.update(tracks)
    if args.strip not in named:
        raise SystemExit("no strip with that name")
    strip = named[args.strip]
    chain = [strip] + [buses[n] for n in args.bus if n in buses]
    lanes = [l for s in chain for l in s.get("automation", []) if l.get("param") == "plugin"]
    bands = []
    for s in chain:
        for ins in chain_of(s):
            if short(ins.get("plugin", {}).get("name", "")) == "EQ":
                bands += eq_bands(ins, lanes)
    hpf, lpf, generic, recording, cancelled, rest, move_count = fold(bands)
    cut = ([[20.0, hpf]] if hpf > 20.0 else []) + ([[lpf, 20000.0]] if 0.0 < lpf < 20000.0 else [])
    cut = [[r3(a), r3(b)] for a, b in cut]
    sub = sum(b["gain"] for b in bands if b["type"] in ("bell", "shelf") and b["gain"] > 0 and b["hz"] < SUB_HZ)
    taste = (generic + recording)
    overflow = taste[MAX_TASTE:]
    taste = taste[:MAX_TASTE]
    comp = next((params_of(i) for s in chain for i in chain_of(s) if short(i["plugin"]["name"]) == "Compressor"), {})
    by_id = {s["id"]: s for s in session.get("buses", [])}
    paths, unmatched, disabled = paths_of(strip, by_id, [k for k in args.allow.split(",") if k])
    warnings = []
    for e in taste:
        if e["gain_db"] > 0 and e["hz"] < SUB_HZ and not (hpf > 0 and hpf <= e["hz"] / 2):
            warnings.append("boost under 60 Hz at %.1f Hz needs an HPF at or below %.1f Hz" % (e["hz"], e["hz"] / 2))
        if e["gain_db"] > 0 and any(lo <= e["hz"] <= hi for lo, hi in cut):
            warnings.append("a boost inside a cut band at %.1f Hz" % e["hz"])
    profile = {
        "id": args.id,
        "name": {"en": args.name_en or args.id, "pt": args.name_pt or args.name_en or args.id},
        "source": "Ours: drafted by tools/session-to-profile.py from one hand-made strip; a starting shape to check by listening",
        "version": VERSION,
        "spectrum": {"hz": TARGET_HZ, "db": target_curve(rest, cut)},
        "band_hz": [r3(max(hpf, 20.0)), r3(lpf if lpf else 20000.0)],
        "tonal": 0.8,
        "air_max_db": 3.0,
        "dynamics": {"threshold_db": 4.0, "ratio": r3(comp.get("ratio", 2.0)), "attack_ms": r3(comp.get("attack", 20.0)),
                     "release_ms": r3(comp.get("release", 150.0)), "max_gr_db": 6.0},
        "modern": {"low_boost_max_db": r3(sub + 1.0) if sub > 0 else 0.0, "hpf_hz": r3(hpf), "cut": [{"lo_hz": a, "hi_hz": b} for a, b in cut],
                   "taste": taste},
        "paths": paths,
        "cpu": {"mode": "gated", "bench_us": 0.0},
    }
    report = {
        "tool_version": VERSION,
        "session_sha256": hashlib.sha256(raw).hexdigest(),
        "reference_sha256": hashlib.sha256(open(args.reference, "rb").read()).hexdigest() if args.reference else None,
        "eq_bands_folded": len(bands),
        "cancelled_stacks": [{"hz": r3(g["hz"]), "net_db": r3(g["gain"]), "members": g["stack"]} for g in cancelled],
        "overflow": overflow,
        "unmatched_paths": unmatched,
        "disabled_paths": disabled,
        "warnings": warnings,
        "cpu_note": "gated until measured by bench_native_finisher_paths (ADR-0011 3.5)",
    }
    return {"profile": profile, "report": report}


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("session")
    ap.add_argument("--strip", required=True, help="name of the track or bus to draft from")
    ap.add_argument("--bus", action="append", default=[], help="a bus of the role chain (repeatable)")
    ap.add_argument("--id", required=True, help="our profile id, never a name from the session")
    ap.add_argument("--name-en")
    ap.add_argument("--name-pt")
    ap.add_argument("--allow", default="", help="comma list of catalogue kinds this role may match, in priority order")
    ap.add_argument("--reference", help="layer-1 measurement of the raw strip (recorded by hash)")
    ap.add_argument("--profile-only", action="store_true")
    args = ap.parse_args(argv)
    raw = open(args.session, "rb").read()
    out = build(json.loads(raw), raw, args)
    json.dump(out["profile"] if args.profile_only else out, sys.stdout, indent=2, sort_keys=False)
    sys.stdout.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
