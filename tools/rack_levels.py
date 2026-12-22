# SPDX-License-Identifier: GPL-3.0-or-later
"""Pure core of tools/rack-role-levels.py (plan finisher.role_rack section 11f):
closed-loop per-role level balance of the generated rack session.

Nothing here touches an engine, a file or a clock: the targets file is the only
I/O, and rendering, measuring and writing faders arrive as callables on `Env`,
so the whole loop runs on fakes. The engine side (jobs, bypass, restore) is
tools/rack_levels_engine.py.

Level re mix m_r = L_stem_r - L_mix. A constant gain moves a stem's gated
integrated loudness by exactly that gain, so one offset per role lands it on
target; what the mix does in response (every stem moved, so the mix moved by D)
is the common error M, reported and never chased: chasing it would run away
by D per pass. Pass 2 corrects only the spread around M.

Clocks: the research targets are on the BOUNCE clock; the bounce starts
`clock_offset_s` into the session, so every window sent to render.subset is
bounce time + that offset (session time). A role whose group is silent over the
default window (a vocal with long gaps) carries its own window in the
targets file; its stem and the mix are both measured over it.
"""
import hashlib
import json
import math
import os
from dataclasses import dataclass, field

from rack_gain import GAIN_MAX_DB, GAIN_MIN_DB

TARGETS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rack-role-level-targets.json")
SILENT_LUFS = -70.0   # BS.1770 absolute gate: a stem below this has nothing to measure
BLEED_LUFS = -50.0    # a role stem this quiet over its window is bleed or an onset, not a level to chase
MAX_BASELINE_LU = 30.0  # a baseline this far from the target is a wrong window, not a fader to set
TOL_LU = 1.0          # criterion of THIS step (not the final tolerance table)
ROUND_DB = 2


class LevelsError(Exception):
    pass


@dataclass
class Env:
    """Everything the loop needs from the outside.

    render_stem(strip_ids, start_s, end_s) -> path; measure(path) -> LUFS;
    read_faders() -> {strip: dB} of every track; write_faders({strip: dB}, why)
    commits one batch; mix_strips are the strips of the reference render."""
    render_stem: object
    measure: object
    read_faders: object
    write_faders: object
    mix_strips: list = field(default_factory=list)


def load_targets(path=TARGETS):
    with open(path, "r", encoding="utf-8") as f:
        t = json.load(f)
    if t.get("schema") != 1 or not isinstance(t.get("roles"), dict):
        raise LevelsError("%s is not a schema 1 targets file" % path)
    if not finite(t.get("clock_offset_s")):
        raise LevelsError("%s has no numeric clock_offset_s (bounce time to session time)" % path)
    return t


def targets_sha(path=TARGETS):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def target_of(targets, role, domain):
    row = targets["roles"].get(role)
    if row is None:
        return None
    return float(row["main_lu"] if domain == "main" else row["lu"])


def finite(x):
    return isinstance(x, (int, float)) and math.isfinite(x)


def clamp_db(x):
    return max(GAIN_MIN_DB, min(GAIN_MAX_DB, x))


def mean(xs):
    return sum(xs) / len(xs) if xs else 0.0


def to_session(targets, bounce_window):
    """A research-clock window on the session clock; rounded so 115 + 4.465
    prints as 119.465, not 119.46499999999999."""
    off = float(targets["clock_offset_s"])
    return (round(bounce_window[0] + off, 3), round(bounce_window[1] + off, 3))


def default_window(targets):
    return to_session(targets, targets["window_s"])


def role_windows(targets, scored, window):
    """{role: session window}: the role's own `window_bounce_s` when its row has
    one, else `window` (the default, or the operator's --window)."""
    out = {}
    for r in scored:
        own = targets["roles"][r].get("window_bounce_s")
        out[r] = to_session(targets, own) if own else tuple(window)
    return out


def fmt_window(w):
    return "%g-%g" % (w[0], w[1])


def measure_level(env, strips, window, what):
    lufs = env.measure(env.render_stem(list(strips), window[0], window[1]))
    if not finite(lufs) or lufs < SILENT_LUFS:
        raise LevelsError("the %s render over %s s (session time) is silent or not measurable (%r LUFS, gate %.0f): "
                          "there is nothing to balance in that window; nothing was written for it"
                          % (what, fmt_window(window), lufs, SILENT_LUFS))
    return float(lufs)


def measure_round(env, groups, window, windows=None, absolute=None):
    """(L_mix over `window`, {role: level re mix}) for one set of faders. A role
    in `windows` is measured over its own window against the mix over that same
    window; each distinct window's mix is rendered once. `absolute`, when given,
    is filled with each role's stem LUFS (the pre-write guard reads it)."""
    windows = windows or {}
    mixes = {}

    def mix_over(w):
        if w not in mixes:
            mixes[w] = measure_level(env, env.mix_strips, w, "mix")
        return mixes[w]
    l_mix = mix_over(tuple(window))
    rel = {}
    for r in sorted(groups):
        w = tuple(windows.get(r, window))
        stem = measure_level(env, groups[r], w, "stem of '%s'" % r)
        if absolute is not None:
            absolute[r] = stem
        rel[r] = stem - mix_over(w)
    return l_mix, rel


def check_baseline(absolute, levels, targets, windows, domain):
    """Refuse before any fader write when a role's baseline stem over its own
    window is bleed (< BLEED_LUFS) or needs more than MAX_BASELINE_LU to reach
    its target: the window holds no real signal of that role (11f.4: a stretch
    where the vocal is silent made the loop chase an onset by +11.6 dB)."""
    for r in sorted(levels):
        need = target_of(targets, r, domain) - levels[r]
        if absolute[r] < BLEED_LUFS or abs(need) > MAX_BASELINE_LU:
            raise LevelsError("role '%s': its stem over %s s (session time) is %.1f LUFS and %+.1f LU from its target; the "
                              "window holds bleed or an onset, not the role: give the role a window where it plays "
                              "(window_bounce_s in the targets file); nothing was written"
                              % (r, fmt_window(windows.get(r, ())), absolute[r], need))


def stem_strips(groups, targets, role):
    """The strips of a scored role's stem: its own plus those of the roles its
    target row lists in `stem_roles`. A target can belong to a group the builder
    splits in two roles (the lead vocal's level is the lead plus its texture
    tracks'); the extra roles move by the same dB and have no target of their own."""
    strips = list(groups[role])
    for extra in targets["roles"][role].get("stem_roles", []):
        strips += [s for s in groups.get(extra, []) if s not in strips]
    return strips


def split_roles(groups, targets, domain):
    """(scored groups, skipped role names). A role with a target and no strip
    is a refusal: it would be scored on nothing."""
    scored, skipped = {}, []
    for r in sorted(groups):
        if target_of(targets, r, domain) is None:
            skipped.append(r)
        elif not groups[r]:
            raise LevelsError("role '%s' has a target but no strips in the session" % r)
        else:
            scored[r] = stem_strips(groups, targets, r)
    return scored, skipped


def residuals(rel, targets, scored, domain):
    return {r: rel[r] - target_of(targets, r, domain) for r in scored}


def common_and_spread(res, held):
    """M = mean residual of the roles still free to move; spread = residual - M."""
    free = [r for r in res if r not in held]
    big_m = mean([res[r] for r in free])
    return big_m, {r: res[r] - big_m for r in res}


def apply_offsets(faders, scored, offsets):
    """New absolute faders for every strip of the roles in `offsets`, clamped
    to the model range. Returns (new, roles that hit the limit)."""
    new, hit = {}, set()
    for r, o in offsets.items():
        for s in scored[r]:
            want = faders[s] + o
            got = clamp_db(want)
            if abs(got - want) > 1e-9:
                hit.add(r)
            new[s] = round(got, ROUND_DB) + 0.0
    return new, hit


def constant_shift(faders, c):
    """c reduced for all strips equally if it would push one out of range, so
    relative levels are preserved; (c_used, reduced?)."""
    if not faders:
        return 0.0, False
    over = max(f + c - GAIN_MAX_DB for f in faders.values())
    under = max(GAIN_MIN_DB - (f + c) for f in faders.values())
    used = c - over if over > 0 else (c + under if under > 0 else c)
    used = round(used, ROUND_DB) + 0.0
    return used, abs(used - c) > 1e-9


@dataclass
class Result:
    rows: list
    big_m: float
    l_mix0: float
    l_mix_final: float
    l_mix_measured: bool
    c: float
    c_total: float
    c_reduced: bool
    passes: int
    rounds: int
    skipped: list
    clamped: list
    faders: dict
    gains_db: dict
    domain: str
    window: tuple
    ok: bool
    floor: float
    role_windows: dict = field(default_factory=dict)


def solve(env, groups, targets, domain="nomain", window=None, prev=None, passes=2, confirm_level=False):
    """Baseline, pass 1 (offsets to target), passes 2..N (spread only), the
    level-neutral constant, in that order. `groups` is {role: [strip ids]};
    `prev` is a previous run's gains file (its l_mix0 and c are kept). A re-run
    starts from a session that already carries M, so its first pass is spread-only
    too: chasing M again would move the scored roles and leave the unscored ones,
    drifting them by M every run. `window` is the default window in session
    time (None: the targets file's, shifted by its clock offset)."""
    window = tuple(window) if window else default_window(targets)
    scored, skipped = split_roles(groups, targets, domain)
    windows = role_windows(targets, scored, window)
    if not scored:
        raise LevelsError("no role of the session has a target; nothing to balance")
    faders0 = dict(env.read_faders())
    missing = sorted(s for r in scored for s in scored[r] if s not in faders0)
    if missing:
        raise LevelsError("strip(s) %s of the roles file are not in the session" % ", ".join(missing))
    absolute = {}
    l_mix, levels = measure_round(env, scored, window, windows, absolute)
    check_baseline(absolute, levels, targets, {r: windows.get(r, window) for r in scored}, domain)
    rounds = 1
    l_mix0 = float(prev["l_mix0"]) if prev else l_mix
    faders, held = dict(faders0), set()
    for n in range(1, max(1, passes) + 1):
        res = residuals(levels, targets, scored, domain)
        if n == 1 and prev is None:
            offsets = {r: -res[r] for r in scored}
        else:
            _, spread = common_and_spread(res, held)
            offsets = {r: -spread[r] for r in scored if r not in held}
        new, hit = apply_offsets(faders, scored, offsets)
        held |= hit
        env.write_faders(new, "rack-role-levels pass %d" % n)
        faders.update(new)
        l_mix, levels = measure_round(env, scored, window, windows)
        rounds += 1
    return finish(env, groups, scored, skipped, targets, domain, (window, windows), prev, faders0, faders, held, l_mix,
                  levels, l_mix0, rounds, passes, confirm_level)


def finish(env, groups, scored, skipped, targets, domain, windows, prev, faders0, faders, held, l_mix, levels,
           l_mix0, rounds, passes, confirm_level):
    window, role_win = windows
    res = residuals(levels, targets, scored, domain)
    big_m, spread = common_and_spread(res, held)
    c_used, reduced = constant_shift(faders, round(l_mix0 - l_mix, ROUND_DB) + 0.0)
    pre = faders
    if abs(c_used) > 0.0:
        faders = {s: round(f + c_used, ROUND_DB) + 0.0 for s, f in faders.items()}
        env.write_faders(faders, "rack-role-levels level-neutral constant")
    l_final, measured = l_mix + c_used, False
    if confirm_level:
        l_final, measured = measure_level(env, env.mix_strips, window, "mix (confirm)"), True
        rounds += 1
    rows = [row(r, scored[r], targets, domain, levels, role_win[r], res, spread, faders0, pre, faders, held)
            for r in sorted(scored)]
    ok = not held and abs(big_m) <= TOL_LU and all(abs(x["residual"]) <= x["tolerance"] for x in rows)
    floor = max([abs(spread[r]) for r in scored if r not in held] or [0.0])
    gains = {}
    for r, strips in groups.items():
        have = [faders[s] for s in strips if s in faders]
        if have:
            gains[r] = round(mean(have), ROUND_DB) + 0.0
    return Result(rows, big_m, l_mix0, l_final, measured, c_used,
                  round((prev or {}).get("c", 0.0) + c_used, ROUND_DB) + 0.0, reduced, passes, rounds, skipped,
                  sorted(held), faders, gains, domain, tuple(window), ok, floor,
                  {r: w for r, w in role_win.items() if tuple(w) != tuple(window)})


def row(role, strips, targets, domain, levels, window, res, spread, faders0, pre, faders, held):
    return {"role": role, "strips": list(strips), "target": target_of(targets, role, domain), "window": tuple(window),
            "measured": levels[role], "residual": res[role], "spread": spread[role],
            "offset": mean([pre[s] - faders0[s] for s in strips]), "fader": mean([faders[s] for s in strips]),
            "clamped": role in held, "tolerance": float(targets["roles"][role].get("tolerance_lu", TOL_LU))}


def gains_file(result, tsha, passes_run=None):
    """The record --gain measured reads: absolute faders per role (c included)
    from a zero base, plus what a re-run needs to stay referenced to the
    original l_mix0."""
    return {"schema": 1, "gains_db": result.gains_db, "l_mix0": round(result.l_mix0, 3), "c": result.c_total,
            "window_s": list(result.window), "role_windows_s": {r: list(w) for r, w in result.role_windows.items()},
            "targets_sha": tsha, "pass": passes_run or result.passes,
            "domain": result.domain, "clamped": result.clamped}


def table(result):
    out = ["role            strips  target  measured  residual  spread  offset   fader  clamped  window (s, session time)"]
    for x in result.rows:
        out.append("%-15s %6d  %+6.1f  %+8.2f  %+8.2f  %+6.2f  %+6.2f  %+6.2f  %-7s  %s"
                   % (x["role"], len(x["strips"]), x["target"], x["measured"], x["residual"], x["spread"],
                      x["offset"], x["fader"], "CLAMPED" if x["clamped"] else "no", fmt_window(x["window"])))
    return "\n".join(out)


CRITERION = ("level balance within +-%.0f LU per role is the criterion of THIS step, not the final tolerance table; "
             "tone, crest, LRA, width and the whole-mix compare --check are measured elsewhere and may still fail." % TOL_LU)


def report(result):
    lines = [table(result), "",
             "default window %s s session time (research clock + the targets file's clock offset); a role with its own "
             "window is measured against the mix over that same window" % fmt_window(result.window),
             "M (common error, reported, never chased): %+.2f LU" % result.big_m,
             "L_mix0 %.2f LUFS; L_mix_final %.2f LUFS (%s); constant c %+.2f dB%s"
             % (result.l_mix0, result.l_mix_final, "measured" if result.l_mix_measured else "linear prediction",
                result.c, " (reduced to keep every strip in range)" if result.c_reduced else "")]
    if result.skipped:
        lines.append("skipped (no target of their own; a role in a target group moves with it): " + ", ".join(result.skipped))
    for x in result.rows:
        if x["clamped"]:
            lines.append("CLAMPED %s: held at the fader limit, residual %+.2f LU" % (x["role"], x["residual"]))
    if result.domain == "main":
        lines.append("domain main: the Master is nonlinear; spread floor after the passes %.2f LU (never claimed 0)"
                     % result.floor)
    elif result.floor > TOL_LU:
        lines.append("spread %.2f LU after pass %d is above %.1f LU: stopped, not chased" % (result.floor, result.passes, TOL_LU))
    lines.append("balance: " + ("every scored role within +-%.1f LU of its target" % TOL_LU if result.ok
                               else "NOT within +-%.1f LU for every role (or clamped, or |M| > %.1f)" % (TOL_LU, TOL_LU)))
    lines.append(CRITERION)
    return "\n".join(lines)
