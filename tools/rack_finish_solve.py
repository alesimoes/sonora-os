# SPDX-License-Identifier: GPL-3.0-or-later
"""Fit the Finisher's Air, high cut, notes and guitar width from a measured
`sonora-analyze compare` against the reference mix (plan finisher.role_rack 11h,
section 5.6). Runs after rack-loud-solve; rack-role-levels and rack-loud-solve
run once more afterwards because the new stages move level.

`env` is an object with roles(), has_reference(scope), inserts(scope),
params(insert, kind), write(insert, params, why), compare(scope) -> compare
dict (rack = B), reference_stereo(scope), restore(originals). The real one is
rack_finish_engine.EngineEnv; the tests use a fake driven by the same models.
"""
import math
from dataclasses import dataclass, field

import rack_finish_model as m
import rack_finish_stages as st
from rack_finish_engine import FinishError

TOL_AIR_DB, TOL_NOTE_DB, TOL_RIPPLE_DB = 1.5, 1.0, 1.0
TOL_CORR, TOL_SM_DB = 0.05, 1.0
MAX_BASELINE_RMS_DB = 12.0
MIN_CHANGE = 0.02  # a smaller move than this is not written
GUITAR_ROLES = ("guitar_bus", "guitar_base", "guitar_riff")
WIDTH_ROLES = ("guitar_bus", "guitar_base")


def baseline_guard(cmp):
    """Refuse a measurement that cannot be a rack bounce against its reference."""
    bands = [b for b in cmp.get("bands", []) if not b.get("cut_here")]
    if len(bands) < 20:
        raise FinishError("the compare report holds %d usable bands: wrong or empty files; nothing was written" % len(bands))
    gains = [b.get("gain_db") for b in bands]
    if not all(isinstance(g, (int, float)) and math.isfinite(g) for g in gains):
        raise FinishError("the compare report has a non-finite band gain; nothing was written")
    lufs = cmp.get("loudness", {}).get("integrated_lufs")
    if not isinstance(lufs, (int, float)) or lufs < -50.0:
        raise FinishError("the rack bounce is silent (%r LUFS): nothing to fit; nothing was written" % (lufs,))
    top = st.rms(gains)
    if top > MAX_BASELINE_RMS_DB:
        raise FinishError("the bands differ from the reference by %.1f dB rms (> %.0f): these are not the same material, "
                          "or the levels were not solved (run rack-role-levels and rack-loud-solve first); nothing was written"
                          % (top, MAX_BASELINE_RMS_DB))


@dataclass
class Ctx:
    env: object
    budget: int
    dry: bool
    originals: dict = field(default_factory=dict)
    writes: list = field(default_factory=list)
    stages: list = field(default_factory=list)
    notices: list = field(default_factory=list)
    first: dict = field(default_factory=dict)
    last: dict = field(default_factory=dict)
    refs: dict = field(default_factory=dict)

    def measure(self, scope):
        if self.budget <= 0:
            self.notices.append("render budget spent before measuring '%s'" % scope)
            return None
        self.budget -= 1
        cmp = self.env.compare(scope)
        if scope == "mix" and "mix" not in self.first:
            baseline_guard(cmp)
        self.first.setdefault(scope, cmp)
        self.last[scope] = cmp
        return cmp

    def apply(self, insert, cur, new, why):
        """Write only what moves; the first value of every key is kept for the restore."""
        delta = {k: v for k, v in new.items() if abs(v - cur[k]) >= MIN_CHANGE}
        if not delta:
            return False
        self.writes.append({"insert": insert, "why": why, "params": {k: round(v, 3) for k, v in sorted(delta.items())}})
        if not self.dry:
            rec = self.originals.setdefault(insert, {})
            for k in delta:
                rec.setdefault(k, cur[k])
            self.env.write(insert, delta, why)
        return True

    def stage(self, name, scope, before, after, changed):
        self.stages.append({"stage": name, "scope": scope, "before_rms_db": round(before, 2),
                            "after_model_rms_db": round(after, 2), "written": changed})


def in_range(bands, lo, hi):
    return [b for b in bands if lo <= b["center_hz"] <= hi and not b.get("cut_here")]


def stage_air(ctx, master):
    cmp = ctx.last["mix"]
    cur = ctx.env.params(master, "master")
    new, before, after = st.plan_air(cmp["bands"], cur)
    changed = ctx.apply(master, cur, new, "rack-finish-solve: air")
    ctx.stage("air", "mix", before, after, changed)
    return changed


def stage_hicut(ctx, role):
    if not ctx.env.has_reference(role):
        ctx.notices.append("%s: no reference file; high cut not fitted" % role)
        return
    for rnd in range(2):
        cmp = ctx.last[role] if rnd and role in ctx.last else ctx.measure(role)
        if cmp is None:
            return
        changed = False
        for ins in ctx.env.inserts(role):
            cur = ctx.env.params(ins, "track")
            new, before, after = st.plan_hicut(cmp["bands"], cur, st.GUITAR_HICUT_SEED.get(role, 8500.0))
            changed = ctx.apply(ins, cur, new, "rack-finish-solve: %s high cut" % role) or changed
            ctx.stage("hicut round %d" % (rnd + 1), role, before, after, changed)
        if not changed or ctx.dry:
            return
        ctx.measure(role)


def width_off_gate(cmp, ref):
    return [(n, c, s) for n, c, s in st.width_errors(cmp.get("stereo", {}), ref) if abs(c) > TOL_CORR or abs(s) > TOL_SM_DB]


def stage_width(ctx, role):
    """One-dimensional secant per band, at most 3 render rounds, stops inside the gate."""
    if not ctx.env.has_reference(role):
        ctx.notices.append("%s: no reference file; width not fitted" % role)
        return True
    ref = None
    for rnd in range(3):
        cmp = ctx.last[role] if rnd and role in ctx.last else ctx.measure(role)
        if cmp is None:
            return False
        ref = ctx.refs[role] = ctx.env.reference_stereo(role)
        if not width_off_gate(cmp, ref):
            return True
        changed = False
        for ins in ctx.env.inserts(role):
            cur = ctx.env.params(ins, "track")
            new, before, after = st.plan_width(cmp.get("stereo", {}), ref, cur)
            changed = ctx.apply(ins, cur, new, "rack-finish-solve: %s width" % role) or changed
            ctx.stage("width round %d" % (rnd + 1), role, before, after, changed)
        if not changed or ctx.dry:
            return False
        ctx.measure(role)
    cmp = ctx.last[role]
    return not width_off_gate(cmp, ref)


def stage_notes(ctx, master):
    for rnd in range(2):  # fit, then one refine
        cmp = ctx.last["mix"]
        cur = ctx.env.params(master, "master")
        new, before, after = st.plan_notes(cmp["bands"], cur)
        changed = ctx.apply(master, cur, new, "rack-finish-solve: notes")
        ctx.stage("notes round %d" % (rnd + 1), "mix", before, after, changed)
        if not changed or ctx.dry:
            return
        if ctx.measure("mix") is None:
            return


def nearest(bands, hz):
    use = [b for b in bands if not b.get("cut_here")]
    return min(use, key=lambda b: abs(math.log(b["center_hz"] / hz))) if use else None


def final_findings(ctx):
    """What stays out of tolerance in the last measurements (the 11h gate)."""
    out = []
    cmp = ctx.last.get("mix")
    if cmp:
        for b in in_range(cmp["bands"], 10000.0, 18000.0):
            if abs(b["gain_db"]) > TOL_AIR_DB:
                out.append("air: %.0f Hz is %+.1f dB (gate +-%.1f)" % (b["center_hz"], b["gain_db"], TOL_AIR_DB))
        for hz in (127.0, 508.0):
            b = nearest(cmp["bands"], hz)
            if b and abs(b["gain_db"]) > TOL_NOTE_DB:
                out.append("notes: %.0f Hz is %+.1f dB (gate +-%.1f)" % (b["center_hz"], b["gain_db"], TOL_NOTE_DB))
        for lo, hi in ((63.0, 130.0), (700.0, 3200.0)):
            r = st.rms([b["gain_db"] for b in in_range(cmp["bands"], lo, hi)])
            if r > TOL_RIPPLE_DB:
                out.append("notes: ripple %.0f-%.0f Hz is %.2f dB rms (gate %.1f)" % (lo, hi, r, TOL_RIPPLE_DB))
    for role in WIDTH_ROLES:
        if role in ctx.last and role in ctx.refs:
            for n, c, s in width_off_gate(ctx.last[role], ctx.refs[role]):
                out.append("width %s %s: correlation %+.2f, S/M %+.1f dB off" % (role, n, c, s))
    return out


def solve(env, max_renders=20, dry_run=False):
    """Returns the report dict; a failure restores every insert and re-raises."""
    ctx = Ctx(env, max_renders, dry_run)
    masters = env.inserts("master")
    if len(masters) != 1:
        raise FinishError("expected one Main Finisher insert, found %d" % len(masters))
    try:
        ctx.measure("mix")
        stage_air(ctx, masters[0])
        if not dry_run and ctx.stages[-1]["written"]:
            ctx.measure("mix")
        roles = env.roles()
        for role in GUITAR_ROLES:
            if role in roles:
                stage_hicut(ctx, role)
        reached = {}
        for role in WIDTH_ROLES:
            if role in roles and not (role == "guitar_base" and reached.get("guitar_bus")):
                reached[role] = stage_width(ctx, role)
        if "mix" in ctx.last and not dry_run:
            ctx.measure("mix")
        stage_notes(ctx, masters[0])
    except BaseException:
        if not dry_run and ctx.originals:
            bad, why = env.restore(ctx.originals)
            if bad:
                ctx.notices.append("RESTORE FAILED for %s: %s" % (", ".join(bad), why))
                print("\n".join(ctx.notices), flush=True)
        raise
    return report_of(ctx, dry_run)


def report_of(ctx, dry):
    return {"dry_run": dry, "stages": ctx.stages, "writes": ctx.writes, "notices": ctx.notices,
            "renders_left": ctx.budget, "out_of_tolerance": [] if dry else final_findings(ctx),
            "before": band_table(ctx.first.get("mix")), "after": band_table(ctx.last.get("mix"))}


def band_table(cmp):
    if not cmp:
        return []
    return [[round(b["center_hz"]), round(b["gain_db"], 2)] for b in cmp["bands"]
            if not b.get("cut_here") and 40.0 <= b["center_hz"] <= 20000.0]


def text(report):
    lines = ["rack-finish-solve%s" % (" (dry run: plan from the baseline measure only)" if report["dry_run"] else "")]
    for s in report["stages"]:
        lines.append("  %-16s %-12s rms %5.2f -> %5.2f dB (model)%s" % (s["stage"], s["scope"], s["before_rms_db"],
                                                                        s["after_model_rms_db"], "" if s["written"] else "  no change"))
    for w in report["writes"]:
        lines.append("%s %s %s" % ("PLAN" if report["dry_run"] else "WROTE", w["insert"], w["params"]))
    lines += ["notice: " + n for n in report["notices"]]
    if not report["dry_run"]:
        pairs = dict((hz, g) for hz, g in report["before"])
        lines.append("band (Hz)   before   after   (A-B dB; negative = rack stronger)")
        for hz, g in report["after"]:
            lines.append("%8d  %+7.2f  %+7.2f" % (hz, pairs.get(hz, 0.0), g))
        lines += ["OUT OF TOLERANCE: " + f for f in report["out_of_tolerance"]] or ["all gates met"]
    return "\n".join(lines)
