# SPDX-License-Identifier: GPL-3.0-or-later
"""Per-role static gain of the rack session (tools/rack-role-gain.json) and
the level-neutral offset; split out of build-rack-session.py, which re-exports
these names."""
import json
import math
import os

GAINS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rack-role-gain.json")


def load_json(path):
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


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
