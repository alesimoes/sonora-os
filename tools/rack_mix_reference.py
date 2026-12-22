# SPDX-License-Identifier: GPL-3.0-or-later
"""Optional mix reference for tools/build-rack-session.py (plan
finisher.role_rack 11g): pan, volume lanes and extra tracks taken from a
finished session, as session DATA. The Finishers still do all the processing.

The reference is opened for reading only, never copied and never named in
the report. Tracks match by exact name (a '.dupN' track is its own track in
both sessions). Mute and solo are never copied: the reference mutes the raw
guitars because it plays a processed print the rack cannot rebuild, so
copying the mute would silence the guitar bed.

Time units: a session stores automation points as [sample, dB] at its own
`sample_rate`; points are rescaled to the backup's rate and kept in samples.
"""
import copy
import json
import os
import re

GUITAR_LANE_TRACK = "Gtr Base Match"  # the reference's guitar-lane track
GUITAR_ROLE = "guitar_base"
LANE_CAP = 256
THIN_DB = 0.05
# Extra tracks need a role the builder knows; anything else is not added.
EXTRA_ROLES = [(re.compile(r"Voz Harm.*"), "vocal_backs"), (re.compile(r"CX\.Tratada"), "snare")]


def add_args(ap):
    ap.add_argument("--mix-reference", metavar="SESSION",
                    help="read-only finished session (file or folder) whose pan, volume lanes (folded "
                         "from the buses they feed) and extra tracks are copied as session data; mute "
                         "and solo are not. Off by default: the rack then shows only what the plug-ins do")
    ap.add_argument("--mix-reference-lanes", choices=("copy", "none"), default="copy",
                    help="with --mix-reference: copy the volume lanes (default) or pan only")


def read_reference(path):
    if os.path.isdir(path):
        files = sorted(f for f in os.listdir(path) if f.endswith(".sonora"))
        if len(files) != 1:
            raise ValueError("expected one .sonora in the mix reference folder")
        path = os.path.join(path, files[0])
    with open(path, "rb") as f:  # read-only, never written
        return json.loads(f.read().decode("utf-8"))


def _ids(o):
    if isinstance(o, dict):
        if isinstance(o.get("id"), int):
            yield o["id"]
        for v in o.values():
            yield from _ids(v)
    elif isinstance(o, list):
        for v in o:
            yield from _ids(v)


def volume_lane(owner):
    for a in owner.get("automation", []):
        if a.get("param") == "volume" and a.get("points"):
            return sorted(([p[0], p[1]] for p in a["points"]), key=lambda p: p[0])
    return []


def value_at(points, t):
    """Linear in dB between points, held flat outside them."""
    if t <= points[0][0]:
        return points[0][1]
    if t >= points[-1][0]:
        return points[-1][1]
    for (t0, v0), (t1, v1) in zip(points, points[1:]):
        if t0 <= t <= t1:
            return v0 if t1 == t0 else v0 + (v1 - v0) * (t - t0) / (t1 - t0)
    return points[-1][1]


def fold(lanes):
    """Point-wise dB sum on the union of the lanes' times."""
    lanes = [l for l in lanes if l]
    if not lanes:
        return []
    times = sorted({p[0] for l in lanes for p in l})
    return [[t, round(sum(value_at(l, t) for l in lanes), 6)] for t in times]


def _deviation(points, i):
    (t0, v0), (t1, v1) = points[i - 1], points[i + 1]
    t, v = points[i]
    line = v0 if t1 == t0 else v0 + (v1 - v0) * (t - t0) / (t1 - t0)
    return abs(v - line)


def thin(points, tol=THIN_DB, cap=LANE_CAP):
    """Drop the interior point whose removal changes the curve least, while
    that change is under `tol` or the lane is over `cap` (endpoints kept).
    Returns (points, forced_db): forced_db > 0 is the worst change a removal
    beyond the tolerance cost, so the cap is reported, never silent."""
    pts = [list(p) for p in points]
    forced = 0.0
    while len(pts) > 2:
        dev, i = min((_deviation(pts, k), k) for k in range(1, len(pts) - 1))
        if dev >= tol and len(pts) <= cap:
            break
        forced = max(forced, dev if dev >= tol else 0.0)
        del pts[i]
    return pts, forced


class MixReference:
    def __init__(self, ref, lanes):
        self.ref = ref
        self.lanes = lanes
        self.buses = {b["id"]: b for b in ref.get("buses", [])}
        names = [t["name"] for t in ref["tracks"]]
        self.tracks = {t["name"]: t for t in ref["tracks"] if names.count(t["name"]) == 1}
        self.scale = 1.0
        self.extras = {}  # name -> role
        self.report = {"pan": [], "lanes": [], "mutes": [], "skipped": [], "added": [], "notes": [],
                       "rack_only": [], "ref_only": []}

    def add_extras(self, doc, zf, root):
        """Append tracks that are unmuted in the reference and absent from the
        backup, only when their audio is in the backup zip. The audio is never
        taken from the reference's own folder."""
        self.scale = doc["sample_rate"] / float(self.ref.get("sample_rate", doc["sample_rate"]))
        have = {t["name"] for t in doc["tracks"]}
        nxt = max(list(_ids(doc)) + list(_ids(self.ref))) + 1
        src_by_id = {s["id"]: s for s in self.ref.get("sources", [])}
        zip_names = set(zf.namelist())
        for t in self.ref["tracks"]:
            if t["name"] in have or t.get("mute") or t.get("kind") != "audio":
                continue
            role = next((r for p, r in EXTRA_ROLES if p.fullmatch(t["name"])), None)
            pl = [p for p in t.get("playlists", []) if p["id"] == t.get("active_playlist")]
            paths = {}
            for p in pl:
                for r in p["regions"]:
                    for s in r["source"]:
                        paths[s["id"]] = src_by_id.get(s["id"], {}).get("path")
            if role is None:
                self.report["skipped"].append("%s (no role)" % t["name"])
            elif not paths or any(not _in_zip(p, root, zip_names) for p in paths.values()):
                self.report["skipped"].append("not in backup: %s" % t["name"])
            else:
                nxt = self._append(doc, t, pl, paths, src_by_id, nxt)
                self.extras[t["name"]] = role
                self.report["added"].append(t["name"])
        return self

    def _append(self, doc, t, pl, paths, src_by_id, nxt):
        by_path = {s["path"]: s["id"] for s in doc["sources"]}
        remap = {}
        for sid, path in sorted(paths.items()):
            if path not in by_path:
                s = copy.deepcopy(src_by_id[sid])
                s["id"] = nxt
                nxt += 1
                doc["sources"].append(s)
                by_path[path] = s["id"]
            remap[sid] = by_path[path]
        c = copy.deepcopy(t)
        c["playlists"] = copy.deepcopy(pl)
        c["id"] = nxt
        c["active_playlist"] = nxt + 1
        nxt += 2
        c["playlists"][0]["id"] = c["active_playlist"]
        for r in c["playlists"][0]["regions"]:
            r["id"] = nxt
            nxt += 1
            for s in r["source"]:
                s["id"] = remap[s["id"]]
        doc["tracks"].append(c)
        return nxt

    def fill_roles(self, roles):
        for n, r in self.extras.items():
            if roles.get(n) is None:
                roles[n] = r

    def _chain_lanes(self, t):
        lanes, seen, bus = [volume_lane(t)], set(), self.buses.get(t.get("output"))
        while bus is not None and bus["id"] not in seen:
            seen.add(bus["id"])
            lanes.append(volume_lane(bus))
            bus = self.buses.get(bus.get("output"))
        return fold(lanes)

    def _scaled(self, pts):
        return [[int(round(t * self.scale)), v] for t, v in pts]

    def apply(self, session, roles):
        guitar = self._chain_lanes(self.tracks[GUITAR_LANE_TRACK]) if GUITAR_LANE_TRACK in self.tracks else []
        rack = {t["name"] for t in session["tracks"]}
        if self.lanes == "copy" and not guitar:
            self.report["notes"].append("no %s lane in the reference: the guitar lanes stay as built" % GUITAR_LANE_TRACK)
        for t in session["tracks"]:
            r = self.tracks.get(t["name"])
            if r is None:
                self.report["rack_only"].append(t["name"])
                continue
            t["pan"] = r["pan"]
            self.report["pan"].append(t["name"])
            if r.get("mute") or r.get("solo"):
                self.report["mutes"].append(t["name"] + (" (solo)" if r.get("solo") and not r.get("mute") else ""))
            if self.lanes == "copy":
                lane = guitar if roles.get(t["name"]) == GUITAR_ROLE and guitar else self._chain_lanes(r)
                self._write_lane(t, lane)
        self.report["ref_only"] = [n for n in sorted(self.tracks) if n not in rack]

    def _write_lane(self, t, lane):
        if not lane:
            return
        pts, forced = thin(self._scaled(lane))
        if forced:
            self.report["notes"].append("%s: lane over %d points, thinned past %.2f dB (worst %.2f dB)"
                                        % (t["name"], LANE_CAP, THIN_DB, forced))
        t["automation"] = [a for a in t["automation"] if a.get("param") != "volume"] + [{"param": "volume", "points": pts}]
        t["automation_mode"] = "read"
        self.report["lanes"].append((t["name"], len(pts)))

    def lines(self):
        r = self.report
        out = ["mix reference: pan %d tracks, lanes %d tracks" % (len(r["pan"]), len(r["lanes"]))]
        out += ["  lane points: " + ", ".join("%s=%d" % x for x in r["lanes"])] if r["lanes"] else []
        out += ["  tracks added: " + ", ".join(r["added"])] if r["added"] else []
        out += ["  skipped: " + ", ".join(r["skipped"])] if r["skipped"] else []
        out += ["  reference mutes ignored: " + ", ".join(r["mutes"])] if r["mutes"] else []
        out += ["  only in the rack (untouched): " + ", ".join(r["rack_only"])] if r["rack_only"] else []
        out += ["  only in the reference (not added): " + ", ".join(r["ref_only"])] if r["ref_only"] else []
        return out + ["  note: " + n for n in r["notes"]]


def _in_zip(path, root, zip_names):
    return (isinstance(path, str) and path.startswith("Audio Files/") and ".." not in path.split("/")
            and (root + "/" + path) in zip_names)


def open_reference(args):
    if not getattr(args, "mix_reference", None):
        return None
    return MixReference(read_reference(args.mix_reference), args.mix_reference_lanes)
