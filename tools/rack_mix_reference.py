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


class MixReferenceError(Exception):
    """A reference the tool cannot use; the builder prints it as 'error:'."""


def _guard(fn):
    """A malformed reference is an operator error, not a traceback."""
    def wrapped(*a, **k):
        try:
            return fn(*a, **k)
        except (KeyError, TypeError, ValueError, IndexError, AttributeError) as e:
            raise MixReferenceError("malformed mix reference (%s: %s)" % (type(e).__name__, e))
    return wrapped

GUITAR_LANE_TRACK = "Gtr Base Match"  # the reference's guitar-lane track
GUITAR_ROLE = "guitar_base"
DB_MIN, DB_MAX = -144.0, 24.0  # the session format's volume range
LANE_CAP = 256
THIN_DB = 0.05
# Extra tracks need a role the builder knows; anything else is not added.
EXTRA_ROLES = [(re.compile(r"Voz Harm.*"), "vocal_backs"), (re.compile(r"CX\.Tratada"), "snare")]


def add_args(ap):
    ap.add_argument("--mix-reference", metavar="SESSION",
                    help="read-only finished session (file or folder) whose pan, volume lanes (folded "
                         "from the buses they feed) and extra tracks are copied as session data; mute "
                         "and solo are not; static gain_db of tracks and buses is not copied, only lanes. Off by default: the rack then shows only what the plug-ins do")
    ap.add_argument("--mix-reference-lanes", choices=("copy", "none"), default="copy",
                    help="with --mix-reference: copy the volume lanes (default) or pan only")


def read_reference(path):
    try:
        if os.path.isdir(path):
            files = sorted(f for f in os.listdir(path) if f.endswith(".sonora"))
            if len(files) != 1:
                raise MixReferenceError("expected one .sonora in the mix reference folder")
            path = os.path.join(path, files[0])
        with open(path, "rb") as f:  # read-only, never written
            ref = json.loads(f.read().decode("utf-8"))
        if not isinstance(ref, dict) or not isinstance(ref.get("tracks"), list):
            raise MixReferenceError("the mix reference is not a session (no tracks)")
        return ref
    except (OSError, ValueError) as e:
        raise MixReferenceError("cannot read the mix reference (%s)" % type(e).__name__)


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


def value_at(points, t, side="right"):
    """Linear in dB between points, held flat outside them. At a frame holding
    a step (several points at one time) `side` picks the value just before
    ("left", the first point there) or just after ("right", the last)."""
    if t <= points[0][0] and (side == "left" or t < points[0][0]):
        return points[0][1]
    if t >= points[-1][0] and (side == "right" or t > points[-1][0]):
        return points[-1][1]
    here = [p for p in points if p[0] == t]
    if here:
        return here[0][1] if side == "left" else here[-1][1]
    a = max((p for p in points if p[0] < t), key=lambda p: p[0])
    b = min((p for p in points if p[0] > t), key=lambda p: p[0])
    return a[1] + (b[1] - a[1]) * (t - a[0]) / (b[0] - a[0])


def clamp_db(v):
    return min(DB_MAX, max(DB_MIN, v))


def fold(lanes):
    """Point-wise dB sum on the union of the lanes' times. A frame where any
    lane steps keeps both sides of the step (the sum before and after).
    Returns (points, clamped): every sum is clamped to the format range and
    `clamped` counts the points that had to be."""
    lanes = [l for l in lanes if l]
    out, clamped = [], 0
    for t in sorted({p[0] for l in lanes for p in l}):
        sides = [sum(value_at(l, t, s) for l in lanes) for s in ("left", "right")]
        for v in ([sides[0]] if abs(sides[0] - sides[1]) < 1e-9 else sides):
            c = clamp_db(v)
            clamped += c != v
            out.append([t, round(c, 6)])
    return out, clamped


def _deviation(points, i):
    (t0, v0), (t1, v1) = points[i - 1], points[i + 1]
    t, v = points[i]
    line = v0 if t1 == t0 else v0 + (v1 - v0) * (t - t0) / (t1 - t0)
    return abs(v - line)


def _least(pts):
    cand = [(_deviation(pts, k), k) for k in range(1, len(pts) - 1)
            if pts[k][0] != pts[k - 1][0] and pts[k][0] != pts[k + 1][0]]
    return min(cand) if cand else (None, None)


def thin(points, tol=THIN_DB, cap=LANE_CAP):
    """Only a lane over `cap` is touched: first drop every interior point
    whose removal changes the curve by less than `tol`, then, if still over
    `cap`, the least important ones (endpoints and both points of a step are
    kept). Returns (points, forced_db): forced_db > 0 is the worst change a
    removal beyond the tolerance cost, so the cap is reported, never silent."""
    pts = [list(p) for p in points]
    forced = 0.0
    if len(pts) <= cap:
        return pts, forced
    while len(pts) > 2:
        dev, i = _least(pts)
        if dev is None or dev >= tol:
            break
        del pts[i]
    while len(pts) > cap:
        dev, i = _least(pts)
        if dev is None:
            break
        forced = max(forced, dev)
        del pts[i]
    return pts, forced


class MixReference:
    def __init__(self, ref, lanes):
        self.ref = ref
        self.lanes = lanes
        self.buses = {b["id"]: b for b in ref.get("buses", [])}
        names = [t["name"] for t in ref["tracks"]]
        self.tracks = {t["name"]: t for t in ref["tracks"] if names.count(t["name"]) == 1}
        self.dups = sorted({n for n in names if names.count(n) > 1})
        self.scale = 1.0
        self.extras = {}  # name -> role
        self.report = {"pan": [], "lanes": [], "mutes": [], "skipped": [], "added": [], "notes": [],
                       "rack_only": [], "ref_only": [], "clamped": []}

    @_guard
    def add_extras(self, doc, zf, root):
        """Append tracks that are unmuted in the reference and absent from the
        backup, only when their audio is in the backup zip. The audio is never
        taken from the reference's own folder."""
        ref_rate = self.ref.get("sample_rate", doc["sample_rate"])
        if not isinstance(ref_rate, (int, float)) or ref_rate <= 0:
            raise MixReferenceError("malformed mix reference (sample_rate %r)" % (ref_rate,))
        self.scale = doc["sample_rate"] / float(ref_rate)
        have = {t["name"] for t in doc["tracks"]}
        nxt = max(list(_ids(doc)) + list(_ids(self.ref))) + 1
        src_by_id = {s["id"]: s for s in self.ref.get("sources", [])}
        zip_names = set(zf.namelist())
        for t in self.ref["tracks"]:
            if t["name"] in have or t.get("mute") or t.get("kind") != "audio":
                continue
            if t["name"] in self.dups:
                self.report["skipped"].append("duplicate name: %s" % t["name"])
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
                for k in ("length", "time_reference"):  # frames at the reference's rate
                    if k in s:
                        s[k] = self._frames(s[k])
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
            self._rescale_region(r, {x["id"]: x.get("length") for x in doc["sources"]})
        doc["tracks"].append(c)
        return nxt

    def _frames(self, n):
        return int(round(n * self.scale))

    def _rescale_region(self, r, src_len):
        """Frame fields follow the backup's rate. The END is rounded, not the
        length, and clamped to the source, so offset + length never passes the
        source's end after rounding (the model rejects that); the fades are
        clamped so that together they fit in the region."""
        r["position"] = self._frames(r["position"])
        start = self._frames(r["source_offset"])
        end = self._frames(r["source_offset"] + r["length"])
        lens = [src_len[x["id"]] for x in r["source"] if isinstance(src_len.get(x["id"]), int)]
        if lens:
            end = min(end, min(lens))
        r["source_offset"], r["length"] = start, max(0, end - start)
        room = r["length"]
        for k in ("fade_in", "fade_out"):
            if isinstance(r.get(k), dict) and "length" in r[k]:
                r[k]["length"] = min(self._frames(r[k]["length"]), room)
                room -= r[k]["length"]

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
        pts, clamped = fold(lanes)
        return self._scaled(pts), clamped

    def _scaled(self, pts):
        return [[self._frames(t), v] for t, v in pts]

    @_guard
    def apply(self, session, roles):
        guitar, g_clamped = self._chain_lanes(self.tracks[GUITAR_LANE_TRACK]) if GUITAR_LANE_TRACK in self.tracks else ([], 0)
        for n in self.dups:
            self.report["notes"].append("duplicate name in the reference, not matched: %s" % n)
        for t in session["tracks"]:
            if roles.get(t["name"]) == GUITAR_ROLE and t["name"] not in self.tracks:
                self.report["notes"].append("guitar_base track %s is not in the reference: it keeps its own lane" % t["name"])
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
                if roles.get(t["name"]) == GUITAR_ROLE and guitar:
                    lane, clamped = guitar, g_clamped
                else:
                    lane, clamped = self._chain_lanes(r)
                self._write_lane(t, lane, clamped)
        self.report["ref_only"] = [n for n in sorted(self.tracks) if n not in rack]

    def _write_lane(self, t, lane, clamped):
        if not lane:
            return
        if clamped:
            self.report["clamped"].append("%s=%d" % (t["name"], clamped))
        pts, forced = thin(lane)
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
        out += ["  points clamped to %g..%g dB: " % (DB_MIN, DB_MAX) + ", ".join(r["clamped"])] if r["clamped"] else []
        out += ["  tracks added: " + ", ".join(r["added"])] if r["added"] else []
        out += ["  skipped: " + ", ".join(r["skipped"])] if r["skipped"] else []
        out += ["  reference mutes ignored: " + ", ".join(r["mutes"])] if r["mutes"] else []
        out += ["  only in the rack (untouched): " + ", ".join(r["rack_only"])] if r["rack_only"] else []
        out += ["  only in the reference (not added): " + ", ".join(r["ref_only"])] if r["ref_only"] else []
        out.append("  static gain_db of tracks and buses is not copied, only lanes; mute and solo are not copied")
        return out + ["  note: " + n for n in r["notes"]]


def _in_zip(path, root, zip_names):
    return (isinstance(path, str) and path.startswith("Audio Files/") and ".." not in path.split("/")
            and (root + "/" + path) in zip_names)


@_guard
def open_reference(args):
    if not getattr(args, "mix_reference", None):
        return None
    return MixReference(read_reference(args.mix_reference), args.mix_reference_lanes)
