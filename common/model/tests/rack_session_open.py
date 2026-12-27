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
    # The fixture has one kept audio track: guitar_base for the default run (the base strips the
    # rules now import), snare for role-level so a non-zero fader (+8 dB) reaches the loader.
    runs = (("zero", "guitar_base", 0.0), ("role-level", "snare", 8.0))
    with tempfile.TemporaryDirectory() as tmp:
        backup = os.path.join(tmp, "backup.zip")
        with zipfile.ZipFile(backup, "w") as zf:
            zf.writestr("Song/Song.sonora", json.dumps(doc))
            for s in doc["sources"]:
                zf.writestr("Song/" + s["path"], b"RIFF")
        for gain, role, want_db in runs:
            roles_path = os.path.join(tmp, "roles-%s.json" % gain)
            with open(roles_path, "w", encoding="utf-8") as f:
                json.dump({t["name"]: role for t in kept}, f)
            out = os.path.join(tmp, "rack-" + gain)
            r = subprocess.run([sys.executable, BUILDER, "--backup", backup, "--roles", roles_path, "--out", out,
                                "--gain", gain] + (["--gain-offset-db", "0"] if gain == "role-level" else []),
                               capture_output=True, text=True)
            if r.returncode != 0:
                print("builder failed (%s): %s" % (gain, r.stderr), file=sys.stderr)
                return 1
            built = os.path.join(out, "rack-%s.sonora" % gain)
            with open(built, "r", encoding="utf-8") as f:
                session = json.load(f)
            if "inserts" in session["monitor_bus"]:
                print("monitor_bus.inserts written while empty", file=sys.stderr)
            gains = {t["gain_db"] for t in session["tracks"]}
            if gains != {want_db}:
                print("gain %s wrote faders %r, wanted %r" % (gain, sorted(gains), want_db), file=sys.stderr)
                return 1
            r = subprocess.run([checker, built], capture_output=True, text=True)
            if r.returncode != 0:
                print("loader (%s): %s" % (gain, r.stderr), file=sys.stderr)
                return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
