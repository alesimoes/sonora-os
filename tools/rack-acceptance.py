#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Print the acceptance commands for a rack session and, only with
--write-report, the report skeleton (plan finisher.role_rack section 0,
"G4 details"). This tool runs nothing: the tester runs the printed commands
once the session is built, then fills the report.

  rack-acceptance.py SESSION_DIR --reference HAND_BOUNCE [--roles roles.json]
                     [--write-report [--report PATH]]
"""
import argparse
import json
import os
import shlex
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPORT = os.path.join(HERE, "..", "planning", "reviews", "role-rack-acceptance.md")
TARGETS = "brain/research/2026-12-20-role-profiles-from-the-mix.json"
# Plan section 0 item 4: defaults, tightened by the role-profile file, never loosened.
TOLERANCES = [
    ("1/6-octave spectrum, 40 Hz-16 kHz, LUFS-normalised", "mean abs distance <= 1.5 dB; no band > 3 dB"),
    ("Integrated LUFS", "+-0.5 LU"),
    ("LRA", "+-1.0 LU"),
    ("True peak", "<= -1.0 dBTP and within +-0.5 dB of the hand bounce"),
    ("Per-section loudness", "each +-1.0 LU"),
    ("Mono-sum loss per band (<150, 150-400, 0.4-2k, 2-8k, >8k)", "each +-1.0 dB"),
    ("L/R balance per band", "each +-0.5 dB"),
    ("Crest, whole and per section", "+-1.0 dB"),
]


def roles_in(path):
    if not path or not os.path.exists(path):
        return []
    with open(path, "r", encoding="utf-8") as f:
        return sorted({r for r in json.load(f).values() if r and r != "skip"})


def commands(session, reference, roles):
    q = shlex.quote
    s = session.rstrip("/")
    cmds = ["tools/build-rack-session.py --check " + q(s),
            "sonora-cli finisher.learn --all",
            "sonora-cli mix.bounce --out " + q(s + "/rack.wav")]
    for r in roles:
        cmds.append("sonora-cli mix.render_subset --role %s --out %s" % (q(r), q("%s/subset_%s.wav" % (s, r))))
    cmds.append("sonora-analyze compare %s %s --targets %s --check" % (q(s + "/rack.wav"), q(reference), TARGETS))
    for r in roles:
        cmds.append("sonora-analyze compare %s %s --check   # per-role: reference stem for %s"
                    % (q("%s/subset_%s.wav" % (s, r)), q("<hand-made stem for %s>" % r), r))
    return cmds


def skeleton(session, reference, cmds):
    rows = "\n".join("| %s | %s | |" % t for t in TOLERANCES)
    return "\n".join([
        "# Role rack acceptance report", "",
        "Session: `%s`" % session, "Reference bounce: `%s`" % reference, "",
        "Result: not run. Pass is reported as \"within tolerance\", never \"same\".", "",
        "## Commands", "", "```", *cmds, "```", "",
        "## Measures (layer 1, `sonora-analyze compare`)", "",
        "| Measure | Tolerance | Result |", "|---|---|---|", rows, "",
        "## Simplification", "", "Output of `tools/build-rack-session.py --check`:", "", "```", "```", "",
        "## Manual touches", "", "None recorded.", "",
        "## Owner listening", "", "Requested with the bounce path.", ""])


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("session")
    ap.add_argument("--reference", required=True)
    ap.add_argument("--roles")
    ap.add_argument("--write-report", action="store_true")
    ap.add_argument("--report", default=REPORT)
    a = ap.parse_args(argv)
    cmds = commands(a.session, a.reference, roles_in(a.roles))
    print("\n".join(cmds))
    if a.write_report:
        try:
            with open(a.report, "x", encoding="utf-8") as f:
                f.write(skeleton(a.session, a.reference, cmds))
        except FileExistsError:
            print("error: %s exists; not overwritten" % a.report, file=sys.stderr)
            return 2
        print("report skeleton: " + a.report)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
