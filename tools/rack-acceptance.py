#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Print the acceptance commands for a rack session; with --check the bus/EQ
gate (the counting of build-rack-session.py --check); with --write-report the
report (plan finisher.role_rack section 0, "G4 details"). This tool runs no
bounce and no compare: the tester runs the printed commands once the session
is built. Given --compare RESULT.json, --write-report writes the measured
table; without it, a skeleton.

  rack-acceptance.py SESSION_DIR --reference HAND_BOUNCE [--roles roles.json]
                     [--check] [--write-report [--report PATH] [--compare RESULT.json]
                      [--overwrite]]

RESULT.json is either the stdout of `sonora-analyze compare HAND RACK` (schema
"sonora.measure_report", kind "compare"), or the hand-written shape
{"status": "within tolerance" | "NOT within tolerance",
 "rows": [{"measure": ..., "result": ...}], "findings": [...], "notes": [...]}.

Sign: `sonora-analyze compare A B` reports B against the target A, and every
delta (band gain_db, tone delta_db, the "off" in its stderr) is A minus B. The
commands below put the HAND bounce first, so every delta in the report is HAND
MINUS RACK: positive = the rack is weaker, negative = the rack is stronger.
Loudness and stereo are those of the second file, the rack.
"""
import importlib.util
import argparse
import json
import os
import shlex
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPORT = os.path.join(HERE, "..", "planning", "reviews", "role-rack-acceptance.md")
DELTA_LABEL = "A minus B; with the printed order A = hand, so hand minus rack (positive = rack weaker)"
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


def load_builder():
    """build-rack-session.py has a hyphen, so it is loaded by path: its count()
    is the one counting the gate uses, not a second copy."""
    spec = importlib.util.spec_from_file_location("build_rack_session", os.path.join(HERE, "build-rack-session.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def session_gate(session):
    builder = load_builder()
    try:
        return builder.check(session)
    except (builder.RackError, OSError) as e:
        print("error: %s" % e, file=sys.stderr)
        return 2


def roles_in(path):
    if not path or not os.path.exists(path):
        return []
    with open(path, "r", encoding="utf-8") as f:
        return sorted({r for r in json.load(f).values() if r and r != "skip"})


def commands(session, reference, roles):
    q = shlex.quote
    s = session.rstrip("/")
    cmds = ["tools/build-rack-session.py --check " + q(s),
            "# Learn: sonora-analyze finisher-learn, then insert.set_params per insert (MCP tool of sonora-agent-tools)",
            "# bounce: bounce.mix (MCP tool of sonora-agent-tools); the engine writes SESSION/Bounced Files/<name>.wav; copy it to " + q(s + "/rack.wav"),
            "tools/rack-loud-solve.py %s --endpoint ENGINE_SOCKET --master-insert ins:master/N" % q(s)]
    for r in roles:
        cmds.append("# stem for %s: render.subset / render.solo (MCP tool of sonora-agent-tools) -> %s"
                    % (r, q("%s/subset_%s.wav" % (s, r))))
    # Hand first: compare's A is the target, B the measured file (cmd_compare.cpp).
    cmds.append("sonora-analyze compare %s %s --check > %s   # deltas = %s" % (q(reference), q(s + "/rack.wav"),
                                                                        q(s + "/compare.json"), DELTA_LABEL))
    for r in roles:
        cmds.append("sonora-analyze compare %s %s --check   # per-role: reference stem for %s, deltas = hand minus rack"
                    % (q("<hand-made stem for %s>" % r), q("%s/subset_%s.wav" % (s, r)), r))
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


def _fmt(x, nd=2):
    return "n/a" if x is None else ("%+.*f" % (nd, x))


def rows_from_compare(d):
    """Measure rows and the verdict from a real `sonora-analyze compare` JSON.
    Its report has no status field; the verdict here is recomputed from the
    report's own tolerances for the spectrum bands and the tone bands, the
    only quantities it carries a hand-vs-rack delta for."""
    tol, lo, st = d.get("tolerances", {}), d.get("loudness", {}), d.get("stereo", {})
    label = DELTA_LABEL
    short = "hand minus rack"
    if d.get("source", "").startswith("A:") and "rack" in d["source"].split(" vs ")[0].lower():
        # The round-1 order (rack first): A is the rack, so the sign flips.
        label = "A minus B with A = the rack: rack minus hand (positive = rack stronger)"
        short = "rack minus hand"
    rows = [("Compared (A = hand target, B = rack)", d.get("source", "")),
            ("Integrated LUFS (rack, not a delta)", _fmt(lo.get("integrated_lufs"), 1)),
            ("LRA (rack, not a delta)", _fmt(lo.get("lra_lu"), 1)),
            ("True peak dBTP (rack, not a delta)", _fmt(lo.get("true_peak_dbtp"), 1)),
            ("Crest dB (rack, not a delta)", _fmt(lo.get("crest_db"), 1)),
            ("Stereo correlation (rack)", _fmt(st.get("correlation"))),
            ("Side/mid dB (rack)", _fmt(st.get("side_mid_db"), 1))]
    rows += [("Stereo %s: correlation / side-mid dB (rack)" % b["name"],
              "%s / %s" % (_fmt(b.get("correlation")), _fmt(b.get("side_mid_db"), 1))) for b in st.get("bands", [])]
    bands = d.get("bands", [])
    bad = []
    if bands:
        worst = max(bands, key=lambda b: abs(b["gain_db"]))
        mean = sum(abs(b["gain_db"]) for b in bands) / len(bands)
        rows += [("Spectrum, mean abs delta, %s" % label, "%.2f dB" % mean),
                 ("Spectrum, worst band, %s" % label,
                  "%s dB at %.0f Hz" % (_fmt(worst["gain_db"]), worst["center_hz"]))]
        limit = tol.get("band_db")
        bad += ["band %.0f Hz: %s dB (%s)" % (b["center_hz"], _fmt(b["gain_db"]), short)
                for b in bands if limit is not None and abs(b["gain_db"]) > limit]
    for t in d.get("tone", []):
        rows.append(("Tone %s, %s" % (t["name"], label), "%s dB" % _fmt(t["delta_db"])))
        limit = tol.get("tone_band_db")
        if limit is not None and abs(t["delta_db"]) > limit:
            bad.append("tone %s: %s dB (%s)" % (t["name"], _fmt(t["delta_db"]), short))
    status = "NOT within tolerance" if bad else "within tolerance (spectrum bands and tone bands only)"
    return {"status": status, "delta_label": label, "rows": [{"measure": m, "result": r} for m, r in rows],
            "findings": bad[:12] + (["... and %d more out of tolerance" % (len(bad) - 12)] if len(bad) > 12 else [])}


def normalise_result(d):
    if "status" in d:
        return d
    if d.get("schema") == "sonora.measure_report":
        return rows_from_compare(d)
    raise ValueError("RESULT.json is neither a report with a status nor a sonora.measure_report")


def measured(session, reference, cmds, result):
    result = normalise_result(result)
    rows = "\n".join("| %s | %s |" % (r["measure"], r["result"]) for r in result.get("rows", []))
    out = ["# Role rack acceptance report", "",
           "Session: `%s`" % session, "Reference bounce: `%s`" % reference, "",
           "Every delta below is " + result.get("delta_label", DELTA_LABEL) + ".", "",
           "Result: %s. Pass is reported as \"within tolerance\", never \"same\"." % result["status"], "",
           "## Commands", "", "```", *cmds, "```", "",
           "## Measures (`sonora-analyze compare`)", "",
           "| Measure | Result |", "|---|---|", rows, ""]
    if result.get("findings"):
        out += ["## Findings", ""] + ["- " + x for x in result["findings"]] + [""]
    out += ["## Manual touches", ""] + (["- " + x for x in result.get("notes", [])] or ["None recorded."]) + [""]
    return "\n".join(out)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("session")
    ap.add_argument("--reference", required=True)
    ap.add_argument("--roles")
    ap.add_argument("--write-report", action="store_true")
    ap.add_argument("--report", default=REPORT)
    ap.add_argument("--check", action="store_true", help="the bus/EQ gate on SESSION")
    ap.add_argument("--compare", help="RESULT.json: the measured table for --write-report")
    ap.add_argument("--overwrite", action="store_true", help="replace an existing report")
    a = ap.parse_args(argv)
    if a.check:
        return session_gate(a.session)
    cmds = commands(a.session, a.reference, roles_in(a.roles))
    print("\n".join(cmds))
    if a.write_report:
        if a.compare:
            try:
                with open(a.compare, "r", encoding="utf-8") as f:
                    text = measured(a.session, a.reference, cmds, json.load(f))
            except (ValueError, OSError) as e:
                print("error: %s: %s" % (a.compare, e), file=sys.stderr)
                return 2
        else:
            text = skeleton(a.session, a.reference, cmds)
        try:
            with open(a.report, "w" if a.overwrite else "x", encoding="utf-8") as f:
                f.write(text)
        except FileExistsError:
            print("error: %s exists; not overwritten" % a.report, file=sys.stderr)
            return 2
        print("report: " + a.report)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
