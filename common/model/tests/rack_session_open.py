#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The session tools/build-rack-session.py writes must open with the real
loader. Builds a tiny backup from a frozen model fixture, runs the builder,
then runs session_load_check (model::deserialize) on the output. The first
version wrote monitor_bus.inserts = [] and the loader refused it.

  rack_session_open.py SESSION_LOAD_CHECK FIXTURE.sonora
"""
import json
import os
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
BUILDER = os.path.join(HERE, "..", "..", "..", "tools", "build-rack-session.py")


def main(checker, fixture):
    with open(fixture, "r", encoding="utf-8") as f:
        doc = json.load(f)
    kept = [t for t in doc["tracks"] if t["kind"] == "audio" and not t["mute"]]
    roles = {t["name"]: "vocal_lead" for t in kept}
    with tempfile.TemporaryDirectory() as tmp:
        backup = os.path.join(tmp, "backup.zip")
        with zipfile.ZipFile(backup, "w") as zf:
            zf.writestr("Song/Song.sonora", json.dumps(doc))
            for s in doc["sources"]:
                zf.writestr("Song/" + s["path"], b"RIFF")
        roles_path = os.path.join(tmp, "roles.json")
        with open(roles_path, "w", encoding="utf-8") as f:
            json.dump(roles, f)
        out = os.path.join(tmp, "rack")
        r = subprocess.run([sys.executable, BUILDER, "--backup", backup, "--roles", roles_path, "--out", out],
                           capture_output=True, text=True)
        if r.returncode != 0:
            print("builder failed: " + r.stderr, file=sys.stderr)
            return 1
        built = os.path.join(out, "rack.sonora")
        with open(built, "r", encoding="utf-8") as f:
            if "inserts" in json.load(f)["monitor_bus"]:
                print("monitor_bus.inserts written while empty", file=sys.stderr)
        r = subprocess.run([checker, built], capture_output=True, text=True)
        if r.returncode != 0:
            print("loader: " + r.stderr, file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
