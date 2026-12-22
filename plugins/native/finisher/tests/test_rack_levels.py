# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/rack_levels.py (plan finisher.role_rack 11f): the pure loop on a fake
world, no engine and no sonora-analyze. Usage: test_rack_levels.py RACK_LEVELS_PY"""
import importlib.util
import json
import math
import os
import sys

tool = os.path.abspath(sys.argv[1])
sys.path.insert(0, os.path.dirname(tool))
spec = importlib.util.spec_from_file_location("rack_levels", tool)
rl = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rl)


def check(cond, what):
    if not cond:
        print("FAIL: " + what)
        sys.exit(1)


def near(a, b, tol=0.05):
    return abs(a - b) <= tol


def fake_targets(**lu):
    return {"schema": 1, "clock_offset_s": 4.465, "window_s": [115, 170], "roles": {r: {"lu": v, "main_lu": v, "tolerance_lu": 1.0} for r, v in lu.items()}}


class World:
    """Stem level = power sum of its strips (raw level + fader); the mix is the
    power sum of every strip; `slope` < 1 is a compressive Master (domain main).
    `fixed_mix` freezes the mix level for the clamp test."""

    def __init__(self, raw, roles, slope=1.0, fixed_mix=None):
        self.raw, self.roles, self.slope, self.fixed_mix = raw, roles, slope, fixed_mix
        self.faders = {s: 0.0 for s in raw}
        self.renders, self.writes = [], []

    def level(self, strips):
        p = sum(10 ** ((self.raw[s] + self.slope * self.faders[s]) / 10) for s in strips)
        return 10 * math.log10(p)

    def env(self, mix_strips=None):
        def render(strips, a, b):
            self.renders.append((tuple(strips), a, b))
            return ("mix",) if set(strips) == set(self.raw) else tuple(strips)

        def measure(token):
            if token == ("mix",) and self.fixed_mix is not None:
                return self.fixed_mix
            return self.level(list(self.raw) if token == ("mix",) else token)

        def write(values, why):
            self.writes.append((dict(values), why))
            self.faders.update(values)
        return rl.Env(render, measure, lambda: dict(self.faders), write, list(self.raw))


def refused_before_write(w, targets, role, what):
    """The pre-write guard: the role named, no strip fader written."""
    try:
        rl.solve(w.env(), groups_of(w), targets)
        check(False, what + ": must refuse")
    except rl.LevelsError as e:
        check(role in str(e) and "nothing was written" in str(e) and not w.writes, "%s, nothing written: %s" % (what, e))


def groups_of(w):
    g = {}
    for s, r in w.roles.items():
        g.setdefault(r, []).append(s)
    return g


TARGETS = fake_targets(snare=-6.0, kick=-9.0, bass=-8.0, keys=-7.0)


def world(**kw):
    raw = {"s1": -30.0, "s2": -31.0, "s3": -29.0, "k1": -20.0, "b1": -22.0, "e1": -26.0, "h1": -35.0}
    roles = {"s1": "snare", "s2": "snare", "s3": "snare", "k1": "kick", "b1": "bass", "e1": "keys", "h1": "hats"}
    return World(raw, roles, **kw)


# 1. Convergence: after pass 1 every role sits at target plus the common error; pass 2 offsets are 0.
w = world()
res = rl.solve(w.env(), groups_of(w), TARGETS, passes=2)
p1, p2 = w.writes[0][0], w.writes[1][0]
check(all(near(p2[s], p1[s]) for s in p1), "pass 2 offsets are 0 in the linear model: %r %r" % (p1, p2))
check(all(near(x["residual"], res.big_m) for x in res.rows), "every role at target + M: %r M=%.2f" % (res.rows, res.big_m))
check(all(near(x["spread"], 0.0) for x in res.rows), "spread 0 after the passes")
check(res.rounds == 3, "three render rounds, not more: %d" % res.rounds)
check(len(w.renders) == 3 * (1 + 4), "mix + 4 role stems per round (hats skipped): %d" % len(w.renders))

# 1b. A model whose targets add up to a louder mix reports M and does not run away over 5 forced passes.
m_targets = fake_targets(snare=-7.3, kick=-7.3, bass=-7.3)
w = World({"a": -20.0, "b": -22.0, "c": -25.0}, {"a": "snare", "b": "kick", "c": "bass"})
res = rl.solve(w.env(), groups_of(w), m_targets, passes=5)
check(near(res.big_m, 2.5, 0.1), "M reported: %.2f" % res.big_m)
pass_batches = [b for b, why in w.writes if "pass" in why]
check(len(pass_batches) == 5 and all(near(pass_batches[4][s], pass_batches[1][s], 0.1) for s in pass_batches[1]),
      "faders stop moving after pass 2 (no run away): %r" % pass_batches)
check(not res.ok, "|M| 2.5 > 1: not within")

# 2. Reachability: +8 needs no shift and no clamp; +30 is held at +24, flagged, residual listed, later passes keep it.
w = World({"a": -20.0, "b": -30.0}, {"a": "snare", "b": "kick"}, fixed_mix=-20.0)
t = fake_targets(snare=0.0, kick=-2.0)  # a: m=0 -> 0, needs 0; b: m=-10 -> -2, needs +8
res = rl.solve(w.env(), groups_of(w), t)
check(near(w.faders["b"], 8.0, 0.01) and not [x for x in res.rows if x["role"] == "kick"][0]["clamped"], "+8 reached, no clamp")
w = World({"a": -20.0, "b": -49.0}, {"a": "snare", "b": "kick"}, fixed_mix=-20.0)
res = rl.solve(w.env(), groups_of(w), fake_targets(snare=0.0, kick=-1.0))  # b needs +28 (the guard allows 30) -> held at +24
kick = [x for x in res.rows if x["role"] == "kick"][0]
check(w.faders["b"] == 24.0 and kick["clamped"] and res.clamped == ["kick"] and not res.ok, "held at the limit: %r" % kick)
check(near(kick["residual"], -4.0, 0.01), "residual listed: %.2f" % kick["residual"])
check(all(b.get("b", 24.0) == 24.0 for b, _ in w.writes[1:]), "a later pass does not move it")
used, reduced = rl.constant_shift({"x": 23.0, "y": 0.0}, 3.0)
check(used == 1.0 and reduced, "the constant is cut for everyone by the excess: %r" % ((used, reduced),))
used, reduced = rl.constant_shift({"x": -59.0, "y": 0.0}, -3.0)
check(used == -1.0 and reduced, "and from below")

# 2b. Pre-write guard: a baseline stem under -50 LUFS, or more than 30 LU from its target, is refused with the role
# and window named before any write; 28 LU away is still chased (clamp test above).
refused_before_write(World({"a": -20.0, "b": -55.0}, {"a": "snare", "b": "kick"}, fixed_mix=-20.0),
                     fake_targets(snare=0.0, kick=-30.0), "kick", "a stem under -50 LUFS")
refused_before_write(World({"a": -20.0, "b": -45.0}, {"a": "snare", "b": "kick"}, fixed_mix=-20.0),
                     fake_targets(snare=0.0, kick=6.0), "kick", "a baseline 31 LU from its target")
refused_before_write(World({"a": -20.0, "b": -45.0}, {"a": "snare", "b": "kick"}, fixed_mix=-20.0),
                     fake_targets(snare=0.0, kick=-60.0), "kick", "a baseline 35 LU below its target")

# 3. A silent stem, or a role with a target and no strips: refused, names the role, no strip fader written.
w = World({"a": -20.0, "b": -90.0}, {"a": "snare", "b": "kick"})
try:
    rl.solve(w.env(), groups_of(w), fake_targets(snare=-5.0, kick=-10.0))
    check(False, "silent stem must refuse")
except rl.LevelsError as e:
    check("kick" in str(e) and not w.writes, "silent stem named, nothing written: %s" % e)
w = world()
g = groups_of(w)
g["kick"] = []
try:
    rl.solve(w.env(), g, TARGETS)
    check(False, "empty role must refuse")
except rl.LevelsError as e:
    check("kick" in str(e) and not w.writes, "empty role named, nothing written: %s" % e)

# 4/5. hats has no target: skipped, listed, offset 0; the three snare strips move by the same dB, one value per role.
w = world()
res = rl.solve(w.env(), groups_of(w), TARGETS)
check(res.skipped == ["hats"] and "hats" not in [x["role"] for x in res.rows], "hats skipped and listed")
snare = [x for x in res.rows if x["role"] == "snare"][0]
check(len(snare["strips"]) == 3 and any(set(r[0]) == {"s1", "s2", "s3"} for r in w.renders), "the stem carries all three snare strips")
d = {s: w.faders[s] for s in ("s1", "s2", "s3")}
check(near(d["s1"] - d["s2"], 0.0, 0.011) and near(d["s2"] - d["s3"], 0.0, 0.011), "same dB for the three strips: %r" % d)
check(set(res.gains_db) == {"snare", "kick", "bass", "keys", "hats"}, "one value per role, hats included: %r" % res.gains_db)
check(near(res.gains_db["snare"], d["s1"], 0.011), "the role value is the strips' fader")
check(near(w.faders["h1"] - 0.0, res.c, 0.011), "the unscored strip only gets the constant")

# 6. Idempotence: a run on a session already at the solution writes the same faders and offsets 0.
w2 = world()
w2.faders.update(w.faders)
res2 = rl.solve(w2.env(), groups_of(w2), TARGETS, prev={"l_mix0": res.l_mix0, "c": res.c_total})
check(all(near(w2.faders[s], w.faders[s], 0.1) for s in w.faders), "same faders: %r vs %r" % (w2.faders, w.faders))
check(all(near(x["offset"], 0.0, 0.1) for x in res2.rows), "offsets 0: %r" % [x["offset"] for x in res2.rows])

# 7/12. Level-neutral constant referenced to the first l_mix0: the final mix is l_mix0 within 0.05, over 3 runs, with no drift.
w = world()
start = w.level(list(w.raw))
res = rl.solve(w.env(), groups_of(w), TARGETS)
check(near(res.l_mix0, start, 0.001), "l_mix0 is the level before any write")
check(near(w.level(list(w.raw)), start, 0.05), "final mix within 0.05 dB of l_mix0: %.3f vs %.3f" % (w.level(list(w.raw)), start))
check(near(res.l_mix_final, start, 0.05) and not res.l_mix_measured, "the report's L_mix_final is the linear prediction")
check("level-neutral" in w.writes[-1][1] and w.writes[-1][1] != w.writes[1][1], "the constant is the last committed batch")
prev = {"l_mix0": res.l_mix0, "c": res.c_total}
for n in range(3):
    r = rl.solve(w.env(), groups_of(w), TARGETS, prev=prev)
    check(near(r.l_mix0, start, 0.001) and near(w.level(list(w.raw)), start, 0.05), "run %d keeps the original l_mix0: %.3f" % (n, w.level(list(w.raw))))
    prev = {"l_mix0": r.l_mix0, "c": r.c_total}
f = rl.gains_file(r, "sha")
check(f["l_mix0"] == round(start, 3) and f["c"] == r.c_total and f["schema"] == 1 and f["gains_db"] == r.gains_db,
      "the gains file carries l_mix0 and c: %r" % f)
w = world()
rl.solve(w.env(), groups_of(w), TARGETS)
n_plain = len(w.renders)
w = world()
res = rl.solve(w.env(), groups_of(w), TARGETS, confirm_level=True)
check(len(w.renders) == n_plain + 1 and res.l_mix_measured and near(res.l_mix_final, start, 0.05), "--confirm-level adds one mix render")

# 9. A compressive Master: the no-Main loop converges (the world is linear there); domain main reports a floor, never 0.
w = world(slope=0.7)
res = rl.solve(w.env(), groups_of(w), TARGETS, domain="main")
txt = rl.report(res)
check(res.floor > 0.01 and "never claimed 0" in txt, "domain main reports a spread floor: %.3f" % res.floor)
check("not the final tolerance table" in txt and "within tolerance" not in txt, "the report never claims the rack is within tolerance")

# 13. Target group (G4 round 3): vocal_lead's target is the group lead + texture. The stem carries both roles' strips,
# every strip of the group moves by the same dB, the texture role has no target and no row, and a lead alone far
# below the group is not driven to the clamp.
GT = fake_targets(vocal_lead=-3.0, kick=-9.0)
GT["roles"]["vocal_lead"]["stem_roles"] = ["vocal_lead", "vocal_texture"]
vraw = {"v1": -40.0, "t1": -18.0, "t2": -18.0, "k1": -20.0}
vroles = {"v1": "vocal_lead", "t1": "vocal_texture", "t2": "vocal_texture", "k1": "kick"}
w = World(vraw, vroles)
w.faders.update({"v1": 0.0, "t1": 2.0, "t2": 2.0})
f0 = dict(w.faders)
res = rl.solve(w.env(), groups_of(w), GT)
check(any(set(r[0]) == {"v1", "t1", "t2"} for r in w.renders), "the vocal_lead stem carries the texture strips")
check(not any(set(r[0]) == {"v1"} for r in w.renders), "the lead alone is never rendered as the stem")
offs = {s: round(w.writes[0][0][s] - f0[s], 2) for s in ("v1", "t1", "t2")}
check(near(offs["v1"], offs["t1"], 0.011) and near(offs["t1"], offs["t2"], 0.011), "same OFFSET on the group, not the same value: %r" % offs)
check(w.writes[0][0]["t1"] - w.writes[0][0]["v1"] == f0["t1"] - f0["v1"], "unequal starts keep their difference")
vl = [x for x in res.rows if x["role"] == "vocal_lead"][0]
check(len(vl["strips"]) == 3 and not vl["clamped"] and not res.clamped and abs(w.faders["v1"]) < 20.0, "group on target, no clamp: %r" % vl)
check("vocal_texture" not in [x["role"] for x in res.rows] and "vocal_texture" in res.skipped, "texture is not scored, listed as skipped")
check(near(res.gains_db["vocal_texture"] - res.gains_db["vocal_lead"], 2.0, 0.011), "the gains file carries the texture's fader: %r" % res.gains_db)
check(near(vl["residual"], res.big_m), "group residual is the common error")
# other roles are unchanged: kick has no stem_roles and its stem is its own strips.
check(any(set(r[0]) == {"k1"} for r in w.renders), "a role without stem_roles keeps its own stem")
# without the group the same lead alone would be asked to reach the group's level: the defect this test pins.
w = World(vraw, vroles)
w.faders.update({"v1": 0.0, "t1": 2.0, "t2": 2.0})
bad = fake_targets(vocal_lead=-3.0, kick=-9.0)
rl.solve(w.env(), groups_of(w), bad)
check(w.faders["v1"] > 15.0, "no group: the lead alone is driven far up (%.1f dB)" % w.faders["v1"])

# 14. Clock and per-role windows (G4 round 3). Research windows are bounce time; renders get session time
# = bounce + clock_offset_s. A role with window_bounce_s is measured, stem and mix, over its own window.
check(rl.default_window(fake_targets(snare=-5.0)) == (119.465, 174.465), "default window is 115-170 + 4.465, rounded")
w = world()
rl.solve(w.env(), groups_of(w), TARGETS)
check(all((r[1], r[2]) == (119.465, 174.465) for r in w.renders), "no override: every render is 119.465-174.465 session time")
w = world()
rl.solve(w.env(), groups_of(w), TARGETS, window=(10.0, 20.0))
check(all((r[1], r[2]) == (10.0, 20.0) for r in w.renders), "--window stays an override in session time")


class SparseWorld(World):
    """A vocal that only sings in the session window `sing` (bleed elsewhere):
    its stem level depends on the window; the mix is held at `fixed_mix` so the
    loop's arithmetic is exact (the mix's own response is the world test above)."""

    def __init__(self, sing, bleed_db=-60.0, sparse="v1", role="vocal_lead", **kw):
        World.__init__(self, {sparse: -30.0, "k1": -20.0, "b1": -25.0}, {sparse: role, "k1": "kick", "b1": "bass"}, **kw)
        self.sing, self.bleed_db, self.sparse = sing, bleed_db, sparse

    def level_in(self, strips, a, b):
        p = 0.0
        for s in strips:
            raw = self.raw[s] + self.faders[s]
            if s == self.sparse and not (a >= self.sing[0] and b <= self.sing[1]):
                raw = self.bleed_db + self.faders[s]  # gap + bleed over any window that is not the singing one
            p += 10 ** (raw / 10)
        return 10 * math.log10(p)

    def env(self, mix_strips=None):
        def render(strips, a, b):
            self.renders.append((tuple(strips), a, b))
            return (tuple(strips), a, b)
        def measure(tok):
            if set(tok[0]) == set(self.raw) and self.fixed_mix is not None:
                return self.fixed_mix
            return self.level_in(list(tok[0]), tok[1], tok[2])
        return rl.Env(render, measure, lambda: dict(self.faders),
                      lambda values, why: (self.writes.append((dict(values), why)), self.faders.update(values)),
                      list(self.raw))


VT = fake_targets(vocal_lead=-3.0, kick=-9.0, bass=-8.0)
VT["roles"]["vocal_lead"]["window_bounce_s"] = [20, 90]
w = SparseWorld(sing=(24.465, 94.465), fixed_mix=-20.0)
res = rl.solve(w.env(), groups_of(w), VT)
vl = [x for x in res.rows if x["role"] == "vocal_lead"][0]
check(vl["window"] == (24.465, 94.465) and res.role_windows == {"vocal_lead": (24.465, 94.465)}, "the row names its own window: %r" % (vl["window"],))
check([x["window"] for x in res.rows if x["role"] != "vocal_lead"] == [(119.465, 174.465)] * 2, "other roles keep the default window")
mix_wins = {(r[1], r[2]) for r in w.renders if set(r[0]) == set(w.raw)}
check(mix_wins == {(119.465, 174.465), (24.465, 94.465)}, "the mix is measured over the default window and over the role window: %r" % mix_wins)
check(any(set(r[0]) == {"v1"} and (r[1], r[2]) == (24.465, 94.465) for r in w.renders)
      and not any(set(r[0]) == {"v1"} and (r[1], r[2]) == (119.465, 174.465) for r in w.renders),
      "the vocal stem is rendered only over its own window")
check(w.faders["v1"] < 20.0 and not vl["clamped"] and not res.clamped, "no chase to the fader limit: %.1f dB" % w.faders["v1"])
check(near(vl["residual"], res.big_m, 0.1), "level re mix over the role window lands on the section target: %r" % vl)
# the same vocal measured over the default window is bleed: the failure this fixes (fader chased far up).
w = SparseWorld(sing=(24.465, 94.465), fixed_mix=-20.0)
plain = fake_targets(vocal_lead=-3.0, kick=-9.0, bass=-8.0)
refused_before_write(w, plain, "vocal_lead", "without its own window the bleed is refused")
# Idempotence is kept with a role window.
w = SparseWorld(sing=(24.465, 94.465), fixed_mix=-20.0)
first = rl.solve(w.env(), groups_of(w), VT)
w2 = SparseWorld(sing=(24.465, 94.465), fixed_mix=-20.0)
w2.faders.update(w.faders)
second = rl.solve(w2.env(), groups_of(w2), VT, prev={"l_mix0": first.l_mix0, "c": first.c_total})
check(all(near(w2.faders[s], w.faders[s], 0.1) for s in w.faders), "same faders on a re-run with a role window")
check(rl.gains_file(first, "sha")["role_windows_s"] == {"vocal_lead": [24.465, 94.465]}, "the gains file records the role window")
# (d) A silent role window is refused with the window named, nothing written.
w = SparseWorld(sing=(0.0, 1.0), bleed_db=-90.0, fixed_mix=-20.0)
try:
    rl.solve(w.env(), groups_of(w), VT)
    check(False, "a silent role window must refuse")
except rl.LevelsError as e:
    msg = str(e)
    check("vocal_lead" in msg and "24.465-94.465" in msg and "silent" in msg and not w.writes, "refused, window named, nothing written: %s" % msg)
check("24.465-94.465" in rl.report(first) and "119.465-174.465" in rl.table(first), "the table shows the window of every row")
# The informational Main-active table is gone: a stem alone through the Main measures the Main's reaction to a stem
# alone (onset artifacts), not the stem inside the mix (11f.4, 2026-12-22).
check(not hasattr(rl, "info_table"), "no Main-active table in the core")
# A vocal that sings only in the real file's window (session 24.465-94.465) and is silent from 136 s to 172.5 s: the
# role window is chased to a sane fader, never clamped, and no render of the stem touches the gap.
RV = fake_targets(vocal_lead=-3.4, kick=-9.0, bass=-8.0)
RV["roles"]["vocal_lead"]["window_bounce_s"] = rl.load_targets()["roles"]["vocal_lead"]["window_bounce_s"]
w = SparseWorld(sing=(24.465, 94.465), fixed_mix=-20.0)
res = rl.solve(w.env(), groups_of(w), RV)
vl = [x for x in res.rows if x["role"] == "vocal_lead"][0]
check(vl["window"] == (24.465, 94.465) and not vl["clamped"] and not res.clamped and w.faders["v1"] < 20.0,
      "the verse window is chased, not clamped: %r %.1f dB" % (vl["window"], w.faders["v1"]))
check(near(vl["residual"], res.big_m, 0.1), "level re mix over the verse window lands on its target: %r" % vl)
check(all(not (set(r[0]) == {"v1"} and r[2] > 100.0) for r in w.renders), "the vocal stem is never rendered over the 136-172 s gap")
# the old window (150-170 bounce) over the same song is bleed: the +11.6 dB chase this replaces
w = SparseWorld(sing=(24.465, 94.465), fixed_mix=-20.0)
OLD = fake_targets(vocal_lead=-3.0, kick=-9.0, bass=-8.0)
OLD["roles"]["vocal_lead"]["window_bounce_s"] = [150, 170]
refused_before_write(w, OLD, "vocal_lead", "the old s3 window is refused")
# The backs sing in the same stretches: with their own window they are chased and not clamped; over the default
# window (bleed) they are refused before any write, and the Main-bypass restore of the CLI still runs (CLI test).
BT = fake_targets(vocal_backs=-21.2, kick=-9.0, bass=-8.0)
BT["roles"]["vocal_backs"]["window_bounce_s"] = rl.load_targets()["roles"]["vocal_backs"]["window_bounce_s"]
w = SparseWorld(sing=(24.465, 94.465), sparse="vb1", role="vocal_backs", fixed_mix=-20.0)
res = rl.solve(w.env(), groups_of(w), BT)
vb = [x for x in res.rows if x["role"] == "vocal_backs"][0]
check(vb["window"] == (24.465, 94.465) and not vb["clamped"] and not res.clamped and w.faders["vb1"] < 20.0,
      "the backs' verse window is chased, not clamped: %r %.1f dB" % (vb["window"], w.faders["vb1"]))
refused_before_write(SparseWorld(sing=(24.465, 94.465), sparse="vb1", role="vocal_backs", fixed_mix=-20.0),
                     fake_targets(vocal_backs=-21.2, kick=-9.0, bass=-8.0), "vocal_backs", "the backs over the default window are refused")

# Targets file: every row equals the research JSON at its own json_path (the all value, or the section named by the
# row's own window); the rule of decision 4 as amended by 11f.4 (2026-12-22, long vocal gaps).
tfile = rl.load_targets()
research = json.load(open(os.path.join(os.path.dirname(tool), "..", "brain", "research",
                                       "2026-12-20-role-profiles-from-the-mix.json")))


def at(path):
    node = research
    for part in path.split("."):
        node = node[part]
    return node


SECTIONS = {"s1": [115, 130], "s2": [132, 148], "s3": [150, 170]}  # the research JSON's _readme, bounce clock
for role, row in tfile["roles"].items():
    parts = row["json_path"].split(".")
    own = row.get("window_bounce_s")
    key = "all" if own is None else "verse"
    check(row["lu"] == at(row["json_path"]) and row["json_path"].endswith("." + key + ".level_re_mix_nomain_lu"),
          "%s lu matches %s" % (role, row["json_path"]))
    check(row["main_lu"] == at(row["main_json_path"]) and row["main_json_path"].endswith("." + key + ".level_re_mix_main_lu"),
          "%s main_lu matches" % role)
    check(own is None or own == research["roles"][parts[1]][parts[2]]["window_bounce_s"], "%s window is the research window %s" % (role, parts[2]))
check(sorted(r for r, v in tfile["roles"].items() if "window_bounce_s" in v) == ["vocal_backs", "vocal_lead"], "only the two vocals carry their own window")
for sec, span in SECTIONS.items():
    check("[%d, %d]" % tuple(span) in research["_readme"].replace("-", ", ") or "%d-%d" % tuple(span) in research["_readme"],
          "the section windows are those of the research _readme: %s" % sec)
check(research["roles"]["vlead"]["s1"].get("level_re_mix_nomain_lu") is None and research["roles"]["vlead"]["s2"].get("level_re_mix_nomain_lu") is None,
      "the research has no vlead level in s1 and s2 (silent): the reason for the override")
want = {"snare": -5.1, "kick": -12.5, "overheads": -11.4, "bass": -11.1, "guitar_base": -6.3, "guitar_riff": -4.0,
        "guitar_lead": -5.1, "guitar_clean": -16.1, "vocal_lead": -3.4, "vocal_backs": -21.2, "keys": -3.2}
check({r: v["lu"] for r, v in tfile["roles"].items()} == want, "the 0b rows of the plan: window 'all', vocal_lead on the verse window")
vw = tfile["roles"]["vocal_lead"]["window_bounce_s"]
check(vw == [20, 90] and (vw[1] - vw[0]) >= 40, "vocal_lead window is 20-90 s bounce clock (>= 40 s of singing)")
sess = rl.to_session(tfile, vw)
check(sess[0] >= 5.0 and sess[1] <= 100.0, "the window lies where the lead sings (about 5-100 s session), not in the 136-172.5 s gap: %r" % (sess,))
for key, role in (("vlead", "vocal_lead"), ("vback", "vocal_backs")):
    sub = research["roles"][key]["verse"]["sub_windows_nomain_lu"]
    check(all(abs(v - tfile["roles"][role]["lu"]) <= 1.0 for v in sub.values()), "%s: the two half windows agree with the target within 1 LU: %r" % (role, sub))
    check(tfile["roles"][role]["window_bounce_s"] == [20, 90], "%s window is 20-90 s bounce clock" % role)
check(tfile["window_s"] == [115, 170] and tfile["clock_offset_s"] == 4.465, "research window and the clock offset")
check(rl.default_window(tfile) == (119.465, 174.465), "the default window in session time")
check(not {"toms", "hats", "vocal_texture"} & set(tfile["roles"]), "unscored roles")
check(rl.target_of(tfile, "snare", "main") == -6.5 and rl.target_of(tfile, "hats", "nomain") is None, "target_of")
check(rl.target_of(tfile, "vocal_lead", "main") == -3.6, "vocal_lead main target is the verse value")
tv = tfile["roles"]["vocal_lead"]
check(tv["stem_roles"] == ["vocal_lead", "vocal_texture"] and all("stem_roles" not in v for r, v in tfile["roles"].items() if r != "vocal_lead"),
      "only vocal_lead lists stem_roles; the file's roles are all roles the builder knows")
check(all(x in ("vocal_lead", "vocal_texture") for x in tv["stem_roles"]) and tv["stem_roles"][0] == "vocal_lead", "own role first")
print("ok")
