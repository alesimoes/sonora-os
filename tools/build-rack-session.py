#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build the role-rack acceptance session from a raw backup (plan
finisher.role_rack section 0 and "G4 details").

  build-rack-session.py --backup ZIP --roles roles.json --out DIR
  build-rack-session.py --check SESSION_DIR_OR_FILE

The backup zip is opened read-only and unpacked into a scratch directory.
The new session holds only the raw audio tracks (regions, pans, volume
lanes, gain, mute as the backup has them), one AS Track Finisher (engine
Modern, role by name, learn_taste off) per track, one per group bus, one
AS Finisher Master on Main and one shared AS Reverb return. No EQ insert,
no other plug-in. Nothing from the hand-made mix's EQs, buses or inserts is
read. The output is deterministic: same backup and roles, same bytes.

Refuses to write into an existing session folder (a folder holding anything
but the roles file) and never overwrites a file. This tool only writes the
new folder; the real run is the tester's.
"""
import argparse
import hashlib
import json
import math
import os
import re
import shutil
import sys
import tempfile
import uuid
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "..", "plugins", "native", "finisher", "data")
RULES = os.path.join(HERE, "rack-role-rules.json")
GAINS = os.path.join(HERE, "rack-role-gain.json")

FIN_TRACK = ("urn:sonora:native:finisher_track", "AS Track Finisher")
FIN_MASTER = ("urn:sonora:native:finisher", "AS Finisher")
REVERB = ("urn:sonora:native:reverb", "AS Reverb")
BUS_ROLE = {"drums": ("Drum Bus", "drum_bus"), "guitars": ("Guitar Bus", "guitar_bus"),
            "vocals": ("Vocal Bus", "vocal_bus")}
GROUP_OF = {"kick": "drums", "snare": "drums", "toms": "drums", "hats": "drums", "overheads": "drums",
            "guitar_base": "guitars", "guitar_riff": "guitars", "guitar_lead": "guitars",
            "guitar_clean": "guitars", "vocal_lead": "vocals", "vocal_backs": "vocals",
            "vocal_texture": "vocals"}
# The recipes' room send per strip or bus (catalogue C); a role absent here sends nothing.
ROOM_SEND_DB = {"snare": -4.0, "vocal_lead": -9.6, "vocal_backs": -12.0, "keys": -14.0,
                "drum_bus": -16.0, "guitar_bus": -15.0, "vocal_bus": -15.0}
ROOM_PARAMS = [("mix", 100.0), ("decay", 1.2), ("predelay", 22.0), ("size", 55.0),
               ("low_cut", 220.0), ("high_cut", 7500.0), ("width", 100.0)]


class RackError(Exception):
    pass


def load_json(path):
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


def choice_index(path, wanted, prefix=""):
    """Index the plug-in stores: roles are 1 + position among the data
    file's role_ entries (0 = None); master profiles are the file position."""
    ids = [p["id"] for p in load_json(path)["profiles"]]
    if prefix:
        ids = [i[len(prefix):] for i in ids if i.startswith(prefix)]
        base = 1
    else:
        base = 0
    if wanted not in ids:
        raise RackError("profile '%s' is not in %s (the slice that adds it is not merged)" % (wanted, path))
    return ids.index(wanted) + base


class Indexes:
    def __init__(self, data_dir):
        self.data_dir = data_dir
        self.track = os.path.join(data_dir, "profiles_track.json")
        self.master = os.path.join(data_dir, "profiles_master.json")

    def role(self, role_id):
        return choice_index(self.track, role_id, "role_")

    def master_profile(self, name):
        return choice_index(self.master, name)

    def master_role(self, name):
        """The Master's `role` choice (0 = None): 1 + the position among the
        master file's role profiles (those with a `modern` block), the same
        append-only rule as the Track's; `profile` stays the generic default."""
        ps = [p for p in load_json(self.master)["profiles"] if "modern" in p]
        ids = [p["id"] for p in ps]
        if name not in ids:
            raise RackError("master role '%s' is not in %s (the slice that adds it is not merged)" % (name, self.master))
        return ids.index(name) + 1

    def aliases(self):
        """role_alias -> role id, from roles_default.json next to the data
        (absent file: none)."""
        path = os.path.join(self.data_dir, "roles_default.json")
        return load_json(path).get("aliases", {}) if os.path.exists(path) else {}


def role_gain_table(path=GAINS):
    """role -> (db, source), every value a proposal (rack-role-gain.json).
    Derived rows are the plan's per-role level-re-mix target relative to the
    lead vocal minus the rack's current relative level, rounded to 0.5 dB."""
    t = load_json(path)
    ref = t["derived"][t["reference_role"]]["plan_level_re_mix_lu"]
    out = {}
    for role, r in t["derived"].items():
        db = (r["plan_level_re_mix_lu"] - ref) - r["rack_now_rel_vocal_lu"]
        out[role] = (round(db * 2.0) / 2.0 + 0.0, r["source"])
    for role, r in t["fixed"].items():
        out[role] = (float(r["db"]), r["source"])
    return out


def role_raw_levels(path=GAINS):
    """role -> measured raw level re the lead vocal (LU), the weights of the
    level-neutral offset. Only the derived rows carry a measurement."""
    return {r: float(v["rack_now_rel_vocal_lu"]) for r, v in load_json(path)["derived"].items()}


def level_neutral_offset_db(strip_roles, table, raw_lu):
    """Constant (dB, 0.1 dB steps) to SUBTRACT from every role-level gain so
    the mix keeps the zero-gain mix's absolute level: the power sum of the
    strips (each weighted by its role's measured raw power 10^(L/10), L from
    rack_now_rel_vocal_lu) with gains equals the sum at zero gain.
        sum_i P_i 10^((g_i - off)/10) = sum_i P_i   =>
        off = 10 log10( sum_i P_i 10^(g_i/10) / sum_i P_i )
    A strip whose role has no measured level (the fixed rows) is left out of
    the sums but still receives the same offset. It is a power-sum model
    (strips treated as uncorrelated), so it fixes the level to a few LU, not
    to 0.1; the Master loud stage and a bounce settle the rest."""
    num = den = 0.0
    for role in strip_roles:
        if role not in raw_lu:
            continue
        power = 10.0 ** (raw_lu[role] / 10.0)
        num += power * 10.0 ** (table.get(role, (0.0, ""))[0] / 10.0)
        den += power
    if den <= 0.0:
        return 0.0
    return round(10.0 * math.log10(num / den), 1) + 0.0


def describe_gains(table, offset_db=0.0):
    lines = ["role-level gain (PROPOSALS, plain gain-staging per role; not the hand mix's faders):"]
    if offset_db:
        lines.append("level-neutral offset %+.1f dB applied to every strip (listed gains are final: proposal %+.1f)"
                     % (-offset_db, -offset_db))
    for role in sorted(table):
        lines.append("  %-14s %+6.1f dB  <- %s" % (role, table[role][0] - offset_db, table[role][1]))
    return lines


def default_roles(names):
    rules = [(re.compile(p, re.I), r) for p, r in load_json(RULES)["rules"]]
    out = {}
    for n in names:
        hit = [r for p, r in rules if p.fullmatch(n)]
        out[n] = hit[0] if hit else None
    return out


def resolve_roles(strips, roles_path, indexes):
    """Track name -> role id for every strip to import. Returns (roles,
    generated): a generated map is written by the caller before any error,
    so the operator can edit it and rerun."""
    names = [t["name"] for t in strips]
    generated = not (roles_path and os.path.exists(roles_path))
    given = default_roles(names) if generated else load_json(roles_path)
    alias = indexes.aliases()
    # An alias is a name for a role, never a role of its own (roles_default.json).
    return {n: alias.get(given.get(n), given.get(n)) for n in names}, generated


def validate_roles(roles, indexes):
    missing = sorted(n for n, r in roles.items() if r is None)
    if missing:
        raise RackError("no role for track(s): " + ", ".join(missing) + " (edit roles.json; 'skip' leaves one out)")
    bad = set()
    for r in roles.values():
        if r != "skip":
            try:
                indexes.role(r)
            except RackError:
                bad.add(r)
    if bad:
        raise RackError("role(s) without a profile in the data: " + ", ".join(sorted(bad)))


def safe_member(name):
    parts = name.replace("\\", "/").split("/")
    return not (name.startswith("/") or ".." in parts)


def find_session_member(zf):
    cands = [n for n in zf.namelist() if n.endswith(".sonora") and n.count("/") == 1
             and safe_member(n) and "Session File Backups" not in n]
    if len(cands) != 1:
        raise RackError("expected one top-level .sonora in the backup, found %d" % len(cands))
    return cands[0]


def read_backup(zf):
    member = find_session_member(zf)
    raw = zf.read(member)
    return json.loads(raw.decode("utf-8")), member.split("/")[0], hashlib.sha256(raw).hexdigest()


def inside(base, path):
    base, path = os.path.realpath(base), os.path.realpath(path)
    return os.path.commonpath([base, path]) == base


def validate_sources(session, zf, root):
    """Every source path must be a relative Audio Files/ entry present in the
    backup, checked before anything is created: the JSON is untrusted."""
    for s in session["sources"]:
        path = s["path"]
        if not (isinstance(path, str) and safe_member(path) and path.startswith("Audio Files/")
                and not path.endswith("/")):
            raise RackError("unsafe audio path in the backup: %r" % (path,))
        try:
            zf.getinfo(root + "/" + path)
        except KeyError:
            raise RackError("backup has no audio file for " + path)


def extract_kept(zf, root, session, scratch):
    for s in session["sources"]:
        zf.extract(root + "/" + s["path"], scratch)
        if not inside(scratch, os.path.join(scratch, root, s["path"])):
            raise RackError("audio path leaves the scratch folder: " + s["path"])


def kept_strips(doc):
    return [t for t in doc["tracks"] if t.get("kind") == "audio" and not t.get("mute")]


class Ids:
    def __init__(self, start):
        self.n = start

    def next(self):
        self.n += 1
        return self.n


def finisher_insert(ids, kind, mono, params, slot=0):
    pid, name = kind
    plugin = {"format": "lv2", "id": pid + ("-mono" if mono else ""),
              "name": name + (" (mono)" if mono else ""), "version": "1.0"}
    return {"id": ids.next(), "slot": slot, "plugin": plugin, "active": True, "bypass": False,
            "params": params}


def track_params(role_idx):
    return [{"key": "engine", "value": 1.0}, {"key": "role", "value": float(role_idx)},
            {"key": "learn_taste", "value": 0.0}]


def room_send(ids, bus_id, level_db):
    return {"id": ids.next(), "slot": 0, "bus": bus_id, "level_db": level_db, "pan": 0.0,
            "follow_pan": True, "mute": False, "pre": False}


def new_bus(ids, name, output, inserts, sends):
    return {"id": ids.next(), "name": name, "gain_db": 0.0, "pan": 0.0, "mute": False, "solo": False,
            "automation_mode": "read", "output": output, "sends": sends, "automation": [],
            "inserts": inserts}


def strip_copy(t):
    keep = {k: t[k] for k in ("id", "kind", "name", "colour", "channels", "input", "monitor", "pan",
                              "mute", "solo", "solo_safe", "track_punch", "automation_mode") if k in t}
    keep["gain_db"] = t["gain_db"]
    pl = [p for p in t.get("playlists", []) if p["id"] == t["active_playlist"]]
    keep["active_playlist"] = t["active_playlist"]
    keep["playlists"] = pl
    keep["automation"] = [a for a in t.get("automation", []) if a.get("param") == "volume"]
    return keep


def assemble(doc, strips, roles, indexes, out_name, digest, gain, offset_db=0.0):
    ids = Ids(max(_all_ids(doc)))
    gain_table = role_gain_table() if gain == "role-level" else {}
    master_role = indexes.master_role("dense")
    used_groups = sorted({GROUP_OF[roles[t["name"]]] for t in strips if roles[t["name"]] in GROUP_OF})
    main_id = ids.next()
    sala_id = ids.next()
    sala = {"id": sala_id, "name": "Sala", "gain_db": 0.0, "pan": 0.0, "mute": False, "solo": False,
            "automation_mode": "read", "output": main_id, "sends": [], "automation": [],
            "inserts": [{"id": ids.next(), "slot": 0, "plugin": {"format": "lv2", "id": REVERB[0],
                         "name": REVERB[1], "version": "1.0"}, "active": True, "bypass": False,
                         "params": [{"key": k, "value": v} for k, v in ROOM_PARAMS]}]}
    group_bus = {}
    buses = []
    for g in used_groups:
        bname, brole = BUS_ROLE[g]
        gid = ids.next()
        ins = finisher_insert(ids, FIN_TRACK, False, track_params(indexes.role(brole)))
        sends = [room_send(ids, sala_id, ROOM_SEND_DB[brole])]
        b = {"id": gid, "name": bname, "gain_db": 0.0, "pan": 0.0, "mute": False, "solo": False,
             "automation_mode": "read", "output": main_id, "sends": sends, "automation": [],
             "inserts": [ins]}
        group_bus[g] = gid
        buses.append(b)
    master_ins = finisher_insert(ids, FIN_MASTER, False,
                                 [{"key": "engine", "value": 1.0}, {"key": "role", "value": float(master_role)},
                                  {"key": "glue", "value": 100.0}])
    main = {"id": main_id, "name": "Main", "gain_db": 0.0, "pan": 0.0, "mute": False, "solo": False,
            "automation_mode": "read", "output": 0, "sends": [], "automation": [], "inserts": [master_ins]}
    tracks, sources = [], {}
    by_id = {s["id"]: s for s in doc["sources"]}
    for t in strips:
        role = roles[t["name"]]
        c = strip_copy(t)
        if gain == "zero":
            c["gain_db"] = 0.0
        elif gain == "role-level":
            c["gain_db"] = round(gain_table.get(role, (0.0, ""))[0] - offset_db, 1) + 0.0
        c["inserts"] = [finisher_insert(ids, FIN_TRACK, t["channels"] == 1, track_params(indexes.role(role)))]
        c["sends"] = [room_send(ids, sala_id, ROOM_SEND_DB[role])] if role in ROOM_SEND_DB else []
        c["output"] = group_bus.get(GROUP_OF.get(role), main_id)
        tracks.append(c)
        for p in c["playlists"]:
            for r in p["regions"]:
                for s in r["source"]:
                    sources[s["id"]] = by_id[s["id"]]
    out = {k: v for k, v in doc.items() if k not in ("sources", "tracks", "buses", "groups", "folders",
                                                       "monitor_bus", "midi_sources", "left_takes")}
    out["name"] = out_name
    out["session_id"] = str(uuid.uuid5(uuid.NAMESPACE_URL, "sonora-rack:" + digest + ":" + json.dumps(roles, sort_keys=True)
                                                + (":%s:%.1f" % (gain, offset_db) if gain == "role-level" else "")))
    out["save_generation"] = 1
    out["monitor_bus"] = {k: v for k, v in doc["monitor_bus"].items() if k != "inserts"}
    out["sources"] = [sources[k] for k in sorted(sources)]
    out["midi_sources"] = []
    out["tracks"] = tracks
    out["buses"] = [main, sala] + buses
    out["groups"], out["folders"], out["left_takes"] = [], [], []
    return out


def _all_ids(o):
    if isinstance(o, dict):
        if isinstance(o.get("id"), int):
            yield o["id"]
        for v in o.values():
            yield from _all_ids(v)
    elif isinstance(o, list):
        for v in o:
            yield from _all_ids(v)


def refuse_existing(out_dir, roles_path):
    if os.path.lexists(out_dir):
        if not os.path.isdir(out_dir):
            raise RackError("%s exists and is not a folder" % out_dir)
        allowed = {os.path.basename(roles_path)} if roles_path and os.path.dirname(os.path.abspath(roles_path)) == os.path.abspath(out_dir) else set()
        extra = [n for n in os.listdir(out_dir) if n not in allowed]
        if extra:
            raise RackError("%s already holds a session or files (%s); choose a new folder" % (out_dir, extra[0]))


def write_new(path, data):
    with open(path, "xb") as f:
        f.write(data)


def copy_audio(session, root, out_dir):
    audio = os.path.join(out_dir, "Audio Files")
    os.makedirs(audio, exist_ok=True)
    for s in session["sources"]:
        dst = os.path.join(out_dir, s["path"])
        if not inside(audio, os.path.dirname(dst)):
            raise RackError("audio path leaves the session: " + s["path"])
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(os.path.join(root, s["path"]), "rb") as a, open(dst, "xb") as b:
            shutil.copyfileobj(a, b)


def remove_made(out_dir, existed, keep):
    """Undo a failed run: only what this run created."""
    if not existed:
        shutil.rmtree(out_dir, ignore_errors=True)
        return
    for n in os.listdir(out_dir):
        if n != keep:
            p = os.path.join(out_dir, n)
            shutil.rmtree(p, ignore_errors=True) if os.path.isdir(p) else os.remove(p)


def gain_offset(args, strips, roles):
    """The dB subtracted from every role-level gain: --gain-offset-db, else
    the level-neutral value for these strips; 0 for the other --gain modes."""
    if args.gain != "role-level":
        return 0.0
    if args.gain_offset_db is not None:
        return float(args.gain_offset_db)
    return level_neutral_offset_db([roles[t["name"]] for t in strips], role_gain_table(), role_raw_levels())


def build(args):
    indexes = Indexes(args.data)
    refuse_existing(args.out, args.roles)
    scratch = tempfile.mkdtemp(prefix="rack-scratch-")
    existed = os.path.isdir(args.out)
    keep = os.path.basename(args.roles) if args.roles else ""
    try:
        with zipfile.ZipFile(args.backup, "r") as zf:
            doc, root, digest = read_backup(zf)
            strips = kept_strips(doc)
            roles, generated = resolve_roles(strips, args.roles, indexes)
            if generated and args.roles:
                os.makedirs(os.path.dirname(os.path.abspath(args.roles)), exist_ok=True)
                write_new(args.roles, (json.dumps(roles, indent=2, sort_keys=True) + "\n").encode("utf-8"))
                existed = existed or os.path.isdir(args.out)
            validate_roles(roles, indexes)
            strips = [t for t in strips if roles[t["name"]] != "skip"]
            name = os.path.basename(os.path.normpath(args.out))
            offset_db = gain_offset(args, strips, roles)
            session = assemble(doc, strips, roles, indexes, name, digest, args.gain, offset_db)
            validate_sources(session, zf, root)
            extract_kept(zf, root, session, scratch)
        try:
            copy_audio(session, os.path.join(scratch, root), args.out)
            payload = json.dumps(session, indent=2).encode("utf-8") + b"\n"
            write_new(os.path.join(args.out, name + ".sonora"), payload)
            if args.gain == "role-level":
                print("\n".join(describe_gains(role_gain_table(), offset_db)))
        except BaseException:
            remove_made(args.out, existed, keep)
            raise
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
    return 0


def is_eq(insert):
    last = insert["plugin"]["id"].split(":")[-1].replace("-mono", "")
    return last == "eq" or last.endswith("eq") or bool(re.search(r"\beq\b", insert["plugin"].get("name", ""), re.I))


def count(session):
    strips = session["tracks"] + session["buses"] + [session.get("monitor_bus", {})]
    inserts = [i for s in strips for i in s.get("inserts", [])]
    return {"buses": len(session["buses"]), "eq_inserts": sum(1 for i in inserts if is_eq(i)),
            "inserts": len(inserts), "sends": sum(len(s.get("sends", [])) for s in strips),
            "tracks": len(session["tracks"]),
            "regions": sum(len(p["regions"]) for t in session["tracks"] for p in t.get("playlists", []))}


GATE_BUSES, GATE_EQ = 6, 20  # fails above: 7 buses, 21 EQ inserts (owner)


def check(path):
    if os.path.isdir(path):
        files = sorted(f for f in os.listdir(path) if f.endswith(".sonora"))
        if len(files) != 1:
            raise RackError("expected one .sonora in %s" % path)
        path = os.path.join(path, files[0])
    c = count(load_json(path))
    print("%-12s %10s %10s %10s" % ("", "hand-made", "target", "this"))
    print("%-12s %10d %10d %10d" % ("buses", 22, 5, c["buses"]))
    print("%-12s %10d %10d %10d" % ("EQ inserts", 72, 0, c["eq_inserts"]))
    print("%-12s %10d %10s %10d" % ("inserts", 169, "~35", c["inserts"]))
    print("%-12s %10s %10s %10d" % ("sends", "-", "<=1/strip", c["sends"]))
    print("%-12s %10d %10s %10d" % ("tracks", 39, "-", c["tracks"]))
    print("%-12s %10d %10s %10d" % ("regions", 1150, "-", c["regions"]))
    bad = []
    if c["buses"] > GATE_BUSES:
        bad.append("buses %d > %d" % (c["buses"], GATE_BUSES))
    if c["eq_inserts"] > GATE_EQ:
        bad.append("EQ inserts %d > %d" % (c["eq_inserts"], GATE_EQ))
    if bad:
        print("GATE FAILED: " + "; ".join(bad))
        return 1
    print("gate ok (buses <= %d, EQ inserts <= %d)" % (GATE_BUSES, GATE_EQ))
    return 0


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--backup")
    ap.add_argument("--roles")
    ap.add_argument("--out")
    ap.add_argument("--check", metavar="SESSION")
    ap.add_argument("--data", default=DATA, help="finisher data dir with profiles_track/master.json")
    ap.add_argument("--gain", choices=("zero", "role-level", "keep-hand-fader"), default="zero",
                    help="static strip fader: zero (default; the recipes and Learn set the level); "
                         "role-level (opt-in: one proposed trim per role from the plan's level-re-mix "
                         "targets, tools/rack-role-gain.json, printed after the build; plain gain-staging, "
                         "not the hand mix's faders; G4 must be re-run with it and the Master loud stage "
                         "before any claim); keep-hand-fader (A/B diagnostic: the backup's fader). "
                         "role-level is level-neutral: a constant is subtracted from every gain so the "
                         "mix keeps the zero-gain mix's level (see --gain-offset-db)")
    ap.add_argument("--gain-offset-db", type=float, default=None, metavar="DB",
                    help="role-level only: dB SUBTRACTED from every role gain. Default: derived from the data, "
                         "off = 10 log10(sum P_i 10^(g_i/10) / sum P_i) over the strips, P_i = 10^(L_role/10), "
                         "L_role = the role's measured raw level (rack_now_rel_vocal_lu in "
                         "tools/rack-role-gain.json); roles without a measurement are not in the sums but get "
                         "the offset. 0 gives the raw proposals")
    a = ap.parse_args(argv)
    try:
        if a.check:
            return check(a.check)
        if not (a.backup and a.out):
            ap.error("--backup and --out are required")
        return build(a)
    except RackError as e:
        print("error: %s" % e, file=sys.stderr)
        return 2
    except FileExistsError as e:
        print("error: refusing to overwrite %s" % e.filename, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
