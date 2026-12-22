#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The gate counts of build-rack-session.py --check (buses, EQ inserts), split
out so the builder stays under ~500 lines; the builder and rack-acceptance.py
still reach these names through the builder's own namespace."""
import json
import os
import re


class RackError(Exception):
    pass


def load_json(path):
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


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
