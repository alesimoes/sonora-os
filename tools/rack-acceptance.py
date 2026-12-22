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
                      [--a-is hand|rack] [--overwrite]]

RESULT.json is either the stdout of `sonora-analyze compare HAND RACK` (schema
"sonora.measure_report", kind "compare"), or the hand-written shape
{"status": "within tolerance" | "NOT within tolerance",
 "rows": [{"measure": ..., "result": ...}], "findings": [...], "notes": [...]}.

Sign: `sonora-analyze compare A B` reports B against the target A. The per-band
gain_db (and the "off" in its stderr) is A minus B; the tone delta_db is B minus
A, the opposite. The commands below put the HAND bounce first (A = hand), so band
deltas are hand minus rack (positive = rack weaker) and tone deltas rack minus
hand (positive = rack stronger). --a-is rack flips both labels for a compare run
rack first. Loudness and stereo are those of B.
"""
import importlib.util
import argparse
import json
import os
import shlex
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPORT = os.path.join(HERE, "..", "planning", "reviews", "role-rack-acceptance.md")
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


def commands(session, reference, roles, roles_path=None):
    q = shlex.quote
    s = session.rstrip("/")
    cmds = ["tools/build-rack-session.py --check " + q(s),
            "# Learn: sonora-analyze finisher-learn, then insert.set_params per insert (MCP tool of sonora-agent-tools)",
            "# bounce: bounce.mix (MCP tool of sonora-agent-tools); the engine writes SESSION/Bounced Files/<name>.wav; copy it to " + q(s + "/rack.wav"),
            "tools/rack-role-levels.py %s --endpoint ENGINE_SOCKET --roles %s --out %s   # per-role level balance, after Learn, before the loud solve"
            % (q(s), q(roles_path or "ROLES.json"), q(s + "/role-gains.json")),
            "tools/rack-loud-solve.py %s --endpoint ENGINE_SOCKET --master-insert ins:master/N --spectrum-target %s   # tilt once, then trim (above target) or loud (below); the spectrum file is measured from the hand mix earlier, never the hand bounce itself"
            % (q(s), q(s + "/target-spectrum.json"))]
    for r in roles:
        cmds.append("# stem for %s: render.subset / render.solo (MCP tool of sonora-agent-tools) -> %s"
                    % (r, q("%s/subset_%s.wav" % (s, r))))
    # Hand first: compare's A is the target, B the measured file (cmd_compare.cpp).
    cmds.append("sonora-analyze compare %s %s --check > %s   # A = hand: band deltas hand minus rack, tone deltas rack minus hand" % (q(reference), q(s + "/rack.wav"), q(s + "/compare.json")))
    for r in roles:
        cmds.append("sonora-analyze compare %s %s --check   # per-role: reference stem for %s, A = hand"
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
        "## Level balance (tools/rack-role-levels.py)", "",
        "Not run. Within +-1 LU per role is the criterion of that step, not the final tolerance table.", "",
        "## Master fit (tools/rack-loud-solve.py)", "",
        "Not run. Lists the set `tilt`, `trim`, `loud`; they are fitted to this one programme. The 0.8 mean "
        "shelf response behind `tilt` is an assumption (the residual excess is its check). With the guard off "
        "and trim > 0 or tilt != 0 at loud 0 the report says: no true-peak ceiling active.", "",
        "## Simplification", "", "Output of `tools/build-rack-session.py --check`:", "", "```", "```", "",
        "## Manual touches", "", "None recorded.", "",
        "## Owner listening", "", "Requested with the bounce path.", ""])


def _fmt(x, nd=2):
    return "n/a" if x is None else ("%+.*f" % (nd, x))


def delta_labels(a_is):
    """(band label, tone label) for the file order. compare's per-band
    gain_db is A minus B (spectral_measurer.cpp judge()/compare_judged), but
    the tone delta_db is B minus A (measure_core.cpp set_tone(reference=A,
    other=B)): the two have opposite signs for the same pair of files."""
    if a_is == "rack":
        return ("rack minus hand (positive = rack stronger)", "hand minus rack (positive = rack weaker)")
    return ("hand minus rack (positive = rack weaker)", "rack minus hand (positive = rack stronger)")


def rows_from_compare(d, a_is="hand"):
    """Measure rows and the partial verdict from a real `sonora-analyze
    compare` JSON. The report has no status field; the verdict here covers
    the spectrum bands and tone bands only, recomputed from the report's own
    tolerances and skipping cut_here entries as judge() does. Loudness, crest
    and stereo are B's own values, never judged here."""
    tol, lo, st = d.get("tolerances", {}), d.get("loudness", {}), d.get("stereo", {})
    band_label, tone_label = delta_labels(a_is)
    b_name = "rack" if a_is == "hand" else "hand"
    rows = [("Compared (A = %s target, B = %s)" % (a_is, b_name), d.get("source", "")),
            ("Integrated LUFS (B = %s, not a delta)" % b_name, _fmt(lo.get("integrated_lufs"), 1)),
            ("LRA (B, not a delta)", _fmt(lo.get("lra_lu"), 1)),
            ("True peak dBTP (B, not a delta)", _fmt(lo.get("true_peak_dbtp"), 1)),
            ("Crest dB (B, not a delta)", _fmt(lo.get("crest_db"), 1)),
            ("Stereo correlation (B)", _fmt(st.get("correlation"))),
            ("Side/mid dB (B)", _fmt(st.get("side_mid_db"), 1))]
    rows += [("Stereo %s: correlation / side-mid dB (B)" % b["name"],
              "%s / %s" % (_fmt(b.get("correlation")), _fmt(b.get("side_mid_db"), 1))) for b in st.get("bands", [])]
    bands = [b for b in d.get("bands", []) if not b.get("cut_here")]
    bad = []
    if bands:
        worst = max(bands, key=lambda b: abs(b["gain_db"]))
        mean = sum(abs(b["gain_db"]) for b in bands) / len(bands)
        rows += [("Spectrum, mean abs delta (%d bands)" % len(bands), "%.2f dB" % mean),
                 ("Spectrum, worst band, " + band_label,
                  "%s dB at %.0f Hz" % (_fmt(worst["gain_db"]), worst["center_hz"]))]
        limit = tol.get("band_db")
        bad += ["band %.0f Hz: %s dB (%s)" % (b["center_hz"], _fmt(b["gain_db"]), band_label.split(" (")[0])
                for b in bands if limit is not None and abs(b["gain_db"]) > limit]
    for t in d.get("tone", []):
        if t.get("cut_here"):
            continue
        rows.append(("Tone %s, %s" % (t["name"], tone_label), "%s dB" % _fmt(t["delta_db"])))
        limit = tol.get("tone_band_db")
        if limit is not None and abs(t["delta_db"]) > limit:
            bad.append("tone %s: %s dB (%s)" % (t["name"], _fmt(t["delta_db"]), tone_label.split(" (")[0]))
    status = ("NOT within tolerance (spectrum bands and tone bands)" if bad else
              "no spectrum or tone band out of tolerance; the whole is NOT judged here")
    return {"status": status, "band_label": band_label, "tone_label": tone_label,
            "rows": [{"measure": m, "result": r} for m, r in rows],
            "findings": bad[:12] + (["... and %d more out of tolerance" % (len(bad) - 12)] if len(bad) > 12 else [])}


def normalise_result(d, a_is="hand"):
    if "status" in d:
        return d
    if d.get("schema") == "sonora.measure_report":
        return rows_from_compare(d, a_is)
    raise ValueError("RESULT.json is neither a report with a status nor a sonora.measure_report")


def measured(session, reference, cmds, result, a_is="hand"):
    result = normalise_result(result, a_is)
    rows = "\n".join("| %s | %s |" % (r["measure"], r["result"]) for r in result.get("rows", []))
    band_label, tone_label = result.get("band_label"), result.get("tone_label")
    sign = (["Sign: band deltas are " + band_label + "; tone deltas are " + tone_label + ".", ""]
            if band_label else [])
    out = ["# Role rack acceptance report", "",
           "Session: `%s`" % session, "Reference bounce: `%s`" % reference, "", *sign,
           "Result: %s. Pass is reported as \"within tolerance\", never \"same\"." % result["status"], "",
           "Loudness, LRA, crest, true peak and stereo are not judged here: take that verdict from "
           "`sonora-analyze compare --check` (exit 3 = out of tolerance).", "",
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
    ap.add_argument("--a-is", choices=("hand", "rack"), default="hand",
                    help="which bounce was A (first) in the compare run behind --compare; default hand, "
                         "the order of the printed commands")
    ap.add_argument("--overwrite", action="store_true", help="replace an existing report")
    a = ap.parse_args(argv)
    if a.check:
        return session_gate(a.session)
    cmds = commands(a.session, a.reference, roles_in(a.roles), a.roles)
    print("\n".join(cmds))
    if a.write_report:
        if a.compare:
            try:
                with open(a.compare, "r", encoding="utf-8") as f:
                    text = measured(a.session, a.reference, cmds, json.load(f), a.a_is)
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
