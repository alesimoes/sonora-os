# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/session-to-profile.py on the synthetic session (plan finisher.role_rack
S2): deterministic, the folding rules of C2/C3, at most 12 taste entries with
the overflow reported, cut bands as corners, hand-made buses as path specs.
Usage: test_session_to_profile.py TOOL SESSION
"""
import json
import os
import subprocess
import sys

tool, session = sys.argv[1], sys.argv[2]
here = os.path.dirname(os.path.abspath(__file__))


def run(*extra):
    out = subprocess.run([sys.executable, "-I", tool, session, *extra], check=True, capture_output=True)
    return out.stdout


def check(cond, what):
    if not cond:
        print("FAIL: " + what)
        sys.exit(1)


a_args = ["--strip", "Strip A", "--bus", "Role Bus", "--id", "role_synthetic", "--allow", "voice_smash,snare_punch"]
first, second = run(*a_args), run(*a_args)
check(first == second, "same input, same bytes")
doc = json.loads(first)
p, rep = doc["profile"], doc["report"]
t = p["modern"]["taste"]

# The golden the C++ roles test also parses through the schema-2 validator.
golden = open(os.path.join(here, "fixtures", "synthetic_expected_profile.json"), "rb").read()
check(run(*a_args, "--profile-only") == golden, "profile-only output equals the checked-in golden")

# C3: a narrow cut is a `recording` notch, with its automation lane named.
notch = [e for e in t if e["kind"] == "notch"]
check(len(notch) == 1 and notch[0]["origin"] == "recording" and notch[0]["lane"] == "taste_1", "narrow cut -> recording notch + lane")
# C2: bells within 1/6 octave stack into one net entry (+4 and -3 -> +1).
net = [e for e in t if e["kind"] == "bell" and 190 < e["hz"] < 230]
check(len(net) == 1 and abs(net[0]["gain_db"] - 1.0) < 1e-6 and net[0]["origin"] == "generic", "stack folded into a net bell")
# A.9: a sub-60 boost is kept, behind an HPF at or below half its frequency.
sub = [e for e in t if e["hz"] < 60 and e["gain_db"] > 0]
check(len(sub) == 1 and p["modern"]["hpf_hz"] <= sub[0]["hz"] / 2, "sub boost kept behind an HPF")
check(p["modern"]["low_boost_max_db"] == 7.0, "low_boost_max_db = the boost + 1 dB")
check(not rep["warnings"], "no rule warnings")
# The bypassed EQ is not folded; the shelf of the role bus is.
check(rep["eq_bands_folded"] == 6, "six active bands (bypassed insert left out)")
check(any(e["kind"] == "high_shelf" and e["gain_db"] == -2.0 for e in t), "the role bus's shelf is folded in")
# Buses become path specs: a catalogue match at bus gain + send level, the
# muted one listed, the unknown one kept whole.
check(p["paths"] == [{"kind": "voice_smash", "level_db": -8.0}], "the smash bus -> a catalogue path at its level")
check(rep["disabled_paths"] == ["send_2"], "the muted bus is listed")
check(len(rep["unmatched_paths"]) == 1 and rep["unmatched_paths"][0]["stages"][0]["kind"].startswith("unknown:"), "an unknown chain is kept whole")
check(p["cpu"]["mode"] == "gated", "a new profile is gated until measured")
# Never a name from the session.
text = first.decode()
check("Strip" not in text and "Send " not in text and "Role Bus" not in text, "no strip or bus name in the output")

# At most 12 taste entries; the rest is reported, not dropped.
b = json.loads(run("--strip", "Strip B", "--id", "role_overflow"))
check(len(b["profile"]["modern"]["taste"]) == 12 and len(b["report"]["overflow"]) == 4, "12 entries, overflow of 4 reported")
check(all(e["origin"] == "recording" and e["kind"] == "notch" for e in b["profile"]["modern"]["taste"]), "16 narrow cuts are all recording notches")

# A cut band is never a boost: an HPF above 20 Hz is a `cut` corner and the target there is <= 0.
c = json.loads(run("--strip", "Send X", "--id", "role_hpf"))["profile"]
check(c["modern"]["cut"] == [{"lo_hz": 20.0, "hi_hz": 180.0}] and c["modern"]["hpf_hz"] == 180.0, "HPF -> a cut band and a corner")
for hz, db in zip(c["spectrum"]["hz"], c["spectrum"]["db"]):
    check(not (20.0 <= hz <= 180.0 and db > 0.0), "no boost inside the cut band")
print("test_session_to_profile: pass")
