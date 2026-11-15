"""Staffing policy (ADR-0047 section 5): pure decisions, no I/O.

plan() takes a snapshot and returns which tasks get an agent this tick. The
daemon executes the answer; nothing here launches, kills or writes.
"""
import os
import re
import subprocess
from dataclasses import dataclass, field

from harness import shell, siblings

try:
    import tomllib
except ImportError:  # Python < 3.11
    tomllib = None

HARD_CAP = 20
# In paused.json: no new features (no pool_under_floor lead wakes); the
# features already started go on to their PRs.
NEW_WORK = "new"
HOLD = 1e18   # not_before of a task held back until another feature merges
# Priority classes, lowest number first: fix > tester > integrator > engineer
# (below its track floor) > lead/architect > burst engineer.
P_FIX, P_TESTER, P_INTEGRATOR, P_ENGINEER, P_PLANNER, P_BURST = range(6)
POOL_OF_KIND = {"fixer": "fix", "tester": "qa", "integrator": "merge",
                "engineer": "build", "planner": "plan",
                "principal": "principal"}
# Agents whose runs serve the owner directly and spend no hourly budget.
BUDGET_FREE_AGENTS = ("console",)
KIND_OF_STATE = {"ci_fix": "fixer", "qa": "tester", "integrating": "integrator",
                 "queued": "engineer", "building": "engineer",
                 "bugfix": "engineer"}
# Claims are held while a task is anywhere between first launch and the PR.
CLAIMING_STATES = ("building", "bugfix", "qa", "integrating")
DONE_STATES = ("integrating", "pr_open", "ci_fix", "merged")


def max_agents_cap(env=None):
    env = os.environ if env is None else env
    cap = HARD_CAP
    raw = env.get("CLAUDE_CODE_MAX_CONCURRENT_SUBAGENTS")
    if raw:
        try:
            cap = min(cap, int(raw))
        except ValueError:
            pass
    return max(cap, 0)


@dataclass
class Config:
    cap: int = field(default_factory=max_agents_cap)
    floors: dict = field(default_factory=lambda: {"daw": 8, "os": 4,
                                                  "plugin": 2})
    max_testers: int = 4
    max_fixers: int = 4
    max_integrators: int = 1
    # Escalation to the principal engineer (the only Opus agent): after this
    # many fix rounds on the same cause, after this many hours red, or when
    # max_attempts is spent. One run at a time machine-wide.
    principal_after_fixes: int = 2
    principal_after_hours: float = 3.0
    max_principals: int = 1
    max_stall_resolvers: int = 1   # principal runs for stalled features
    max_open_prs: int = 10
    max_ready_unpr: int = 6
    max_active_features: int = 10   # features planned or built at once
    # Work runs (engineer, tester, integrator, fixer, principal) and planner
    # runs (lead, architect, janitor) have separate hourly budgets: short
    # planner wakes must never use up the builders' (2026-11-08).
    max_runs_per_hour: int = 60
    max_planner_runs_per_hour: int = 20
    lead_wake_cooldown_s: float = 1800.0  # per track, pool_under_floor wakes
    max_turns: int = 80
    tick_s: float = 30.0
    working_s: float = 600.0
    suspect_s: float = 900.0
    stalled_s: float = 1800.0
    build_s: float = 3600.0
    tester_s: float = 2700.0
    ceiling_s: float = 10800.0
    max_attempts: int = 3
    backoff_s: tuple = (60.0, 300.0, 900.0)
    pause_default_s: float = 1800.0
    ci_poll_s: float = 120.0    # between `gh pr checks` calls per PR
    janitor_every: int = 3      # merges between janitor runs
    done_grace_s: float = 30.0  # wait for result.json after a `done` message
    permission_mode: str = "acceptEdits"
    seeds: dict = field(default_factory=dict)  # kind -> last used number
    live_pools: object = None  # None: every pool is live when not dry-run
    train_slots: int = 6        # adopted PRs with CI in flight at once
    daemon_merge: bool = True   # the daemon merges green PRs itself; no
    #                             detached merge-when-green watcher per PR
    # [supervisor] table: thresholds of the watchdog (harness/supervisor.py
    # Thresholds lists the keys and defaults).
    supervisor: dict = field(default_factory=dict)
    # ADR-0061: a PR's gate is its GitHub checks (the micro build and its
    # tests); the full build runs nightly on main, and a red run there
    # opens a fix task (harness/nightly.py).
    self_update_max_defer_s: float = 600.0   # harness/selfupdate bound
    nightly_workflow: str = "nightly.yml"
    nightly_workflows: tuple = ("nightly.yml", "nightly-boot.yml")
    nightly_poll_s: float = 900.0

    def __post_init__(self):
        self.cap = min(int(self.cap), HARD_CAP)


def load_config(path=None, env=None):
    cfg = Config(cap=max_agents_cap(env))
    if path and os.path.exists(path) and tomllib is not None:
        with open(path, "rb") as f:
            data = tomllib.load(f)
        for k, v in data.items():
            if k == "floors":
                cfg.floors = dict(v)
            elif k in ("seeds", "supervisor"):
                setattr(cfg, k, dict(v))
            elif k == "backoff_s":
                cfg.backoff_s = tuple(float(x) for x in v)
            elif hasattr(cfg, k):
                setattr(cfg, k, v)
        cfg.cap = min(int(cfg.cap), max_agents_cap(env))
    return cfg


def globs_overlap(a, b):
    """Conservative: two globs overlap when their literal prefixes nest."""
    def prefix(g):
        i = min([n for n in (g.find(c) for c in "*?[") if n >= 0]
                or [len(g)])
        return g[:i]
    pa, pb = prefix(a), prefix(b)
    return pa.startswith(pb) or pb.startswith(pa)


def files_overlap(xs, ys):
    return any(globs_overlap(a, b) for a in xs for b in ys)


@dataclass
class Launch:
    task_id: str
    kind: str
    pool: str
    priority: int
    reason: str = ""


@dataclass
class Plan:
    launches: list = field(default_factory=list)
    gaps: dict = field(default_factory=dict)
    wakes: list = field(default_factory=list)  # (role, kind, detail)
    seats_free: int = 0
    holds: dict = field(default_factory=dict)  # budget -> reason held


def plan(tasks, runs, cfg, now, stop=False, usage_pause_until=0.0,
         paused=(), hour_budget=None, planner_budget=None, docker_held=()):
    """tasks: store task dicts. runs: active runs as dicts with keys task_id,
    role (kind), working (bool), building (bool), name. paused: the owner's
    paused.json; docker_held: pools held while Docker is down (launch-wise a
    pause, but the gap names Docker, not the owner)."""
    out = Plan()
    docker_held = frozenset(docker_held)
    paused = frozenset(paused) | docker_held
    live = len(runs)
    seats = max(cfg.cap - live, 0)
    out.seats_free = seats
    # Seats left in each hourly budget; None means unlimited.
    left = {"work": hour_budget, "planner": planner_budget}
    for name, n in left.items():
        if n is not None and n <= 0:
            out.holds[name] = "hourly run limit"
    by_id = {t["id"]: t for t in tasks}
    running = {r["task_id"] for r in runs}
    running_names = {r.get("name") for r in runs}
    count = {k: sum(1 for r in runs if r["role"] == k)
             for k in POOL_OF_KIND}
    working_eng = {}
    for r in runs:
        if r["role"] == "engineer" and r.get("working"):
            tr = by_id.get(r["task_id"], {}).get("track")
            working_eng[tr] = working_eng.get(tr, 0) + 1

    work = [t for t in tasks if t["kind"] == "work"]
    by_feature = siblings.by_feature(work)
    # One PR per feature, however many tasks it has.
    open_prs = len({t["feature_id"] or t["id"] for t in work
                    if t["state"] in ("pr_open", "ci_fix")})
    ready_features = ready_feature_ids(tasks)
    ready_unpr = len(ready_features)
    claims = [(t["id"], t["files"]) for t in tasks
              if t["state"] in CLAIMING_STATES and t["kind"] == "work"
              and t["files"]]

    block = None
    if stop:
        block = "kill switch"
    elif usage_pause_until > now:
        block = "usage pause"
    elif seats <= 0:
        block = "cap"

    def paused_for(pool, track):
        return pool in paused or (track is not None and track in paused)

    def ready(t):
        return t["id"] not in running and t["not_before"] <= now

    cands = []  # (class, *queue_key, task, kind)
    eligible_by_track, held_by_track = {}, {}
    for t in tasks:
        kind = "planner" if t["kind"] == "wake" and t["state"] == "queued" \
            else KIND_OF_STATE.get(t["state"]) if t["kind"] == "work" else None
        if kind in ("engineer", "fixer", "integrator") and t["kind"] == "work"                 and t.get("escalated") and t["state"] != "queued":
            kind = "principal"
        if kind == "engineer" and t["not_before"] >= HOLD:
            # Waits for another feature to merge: no engineer can start it,
            # so it must not pass for eligible work and silence the lead
            # (2026-11-13: one held task kept the DAW track at 0 of 8).
            held_by_track[t["track"]] = held_by_track.get(t["track"], 0) + 1
            continue
        if kind is None or not ready(t):
            continue
        if kind in ("fixer", "integrator", "principal") and                 t["state"] in ("ci_fix", "integrating"):
            sibs = by_feature[t["feature_id"] or t["id"]]
            if t["id"] != sibs[0]["id"]:
                continue  # the feature's first task stands for it
            if t["state"] == "integrating" and (t.get("integrated") or any(
                    s["state"] not in DONE_STATES for s in sibs)):
                continue  # waiting for sibling tasks, or PR being opened
            if kind == "fixer" and t.get("fix_kind") in ("conflict",
                                                         "bundle"):
                kind = "integrator"
        if kind == "engineer":
            if not store_deps_ok(t, by_id):
                continue
            mine = t["files"]
            built_on = finished_deps(t, by_id)
            if t["state"] == "queued" and mine and any(
                    files_overlap(mine, c) for tid, c in claims
                    if tid not in built_on):
                continue
            eligible_by_track[t["track"]] = \
                eligible_by_track.get(t["track"], 0) + 1
        cls = {"principal": P_FIX, "fixer": P_FIX, "tester": P_TESTER, "integrator": P_INTEGRATOR,
               "engineer": P_ENGINEER, "planner": P_PLANNER}[kind]
        if t["state"] == "ci_fix":
            cls = P_FIX  # a conflict run is as urgent as a CI fix
        cands.append((cls, *queue_key(t, kind), t["id"], kind))
    cands.sort()

    launched = 0
    new_claims = []

    def budget_of(kind, t):
        """The hourly budget a launch spends, or None for the owner's console:
        the owner's answers must never wait for the planners' hour, nor eat
        it (2026-11-08: console replies used 5 of 20 planner runs)."""
        if kind == "planner" and t.get("agent") in BUDGET_FREE_AGENTS:
            return None
        return "planner" if kind == "planner" else "work"

    def can(kind, t):
        pool = POOL_OF_KIND[kind]
        b = budget_of(kind, t)
        if b is not None and left[b] is not None and left[b] <= 0:
            return False
        if paused_for(pool, t["track"] if kind != "planner" else None):
            return False
        # No gate on runs in the build-slot queue: the lock serialises every
        # build, and engineers kept that queue full so QA never started
        # (claude.assistant, 2026-11-14).
        if kind == "tester" and count["tester"] >= cfg.max_testers:
            return False
        if kind == "principal" and count["principal"] >= cfg.max_principals:
            return False  # waits for the slot; never blocks for it
        if kind == "fixer" and count["fixer"] >= cfg.max_fixers:
            return False
        if kind == "integrator" and (
                count["integrator"] >= cfg.max_integrators
                or (t["state"] != "ci_fix" and open_prs >= cfg.max_open_prs)):
            return False
        if kind == "engineer":
            # A sibling of a feature already waiting for its PR completes
            # that feature; refusing it would deadlock the budget.
            if ready_unpr >= cfg.max_ready_unpr and \
                    (t["feature_id"] or t["id"]) not in ready_features:
                return False
            if t["state"] == "queued" and t["files"] and any(
                    files_overlap(t["files"], c) for c in new_claims):
                return False
            # Owner 2026-11-08: the brake on new work is the number of open
            # PRs; while it is reached, seats go to fixers and integrators
            # that merge them. Work already started and bug fixes go on.
            if t["state"] == "queued" and open_prs >= cfg.max_open_prs:
                return False
        if kind == "planner" and t.get("agent") in running_names:
            return False
        return True

    def take(cls, kind, tid, reason=""):
        nonlocal launched, seats
        t = by_id[tid]
        out.launches.append(Launch(tid, kind, POOL_OF_KIND[kind], cls, reason))
        seats -= 1
        budget = budget_of(kind, t)
        if budget is not None and left[budget] is not None:
            left[budget] -= 1
        launched += 1
        count[kind] += 1
        if kind == "engineer":
            working_eng[t["track"]] = working_eng.get(t["track"], 0) + 1
            if t["files"]:
                new_claims.append(t["files"])
        if kind == "planner":
            running_names.add(t.get("agent"))

    taken = set()
    if block is None:
        # Pass 1: fix, tester, integrator; then engineers below their floor,
        # round-robin across tracks so one track cannot starve another.
        for cls, _, _, tid, kind in cands:
            if seats <= 0:
                break
            if kind not in ("planner", "engineer") and can(kind, by_id[tid]):
                take(cls, kind, tid)
                taken.add(tid)
        queues = {}
        for cls, _, _, tid, kind in cands:
            if kind == "engineer":
                queues.setdefault(by_id[tid]["track"], []).append(tid)
        progress = True
        while seats > 0 and progress:
            progress = False
            for track in sorted(queues):
                if seats <= 0:
                    break
                if working_eng.get(track, 0) >= cfg.floors.get(track, 0):
                    continue
                while queues[track]:
                    tid = queues[track].pop(0)
                    if can("engineer", by_id[tid]):
                        take(P_ENGINEER, "engineer", tid)
                        taken.add(tid)
                        progress = True
                        break
        # Pass 2: lead / architect wake runs borrow a free seat.
        for cls, _, _, tid, kind in cands:
            if seats <= 0:
                break
            if kind == "planner" and can(kind, by_id[tid]):
                take(cls, kind, tid)
                taken.add(tid)
        # Pass 3: burst engineers while seats remain.
        for cls, _, _, tid, kind in cands:
            if seats <= 0:
                break
            if kind == "engineer" and tid not in taken \
                    and can(kind, by_id[tid]):
                take(P_BURST, kind, tid, "burst")
                taken.add(tid)

    for track, floor in sorted(cfg.floors.items()):
        have = working_eng.get(track, 0)
        if have >= floor:
            continue
        if block:
            out.gaps[track] = block
        elif track in docker_held or "build" in docker_held:
            out.gaps[track] = "docker down"
        elif track in paused or "build" in paused:
            out.gaps[track] = "paused"
        elif NEW_WORK in paused:
            # Owner 2026-11-09 (weekly tokens): finish what started, plan
            # nothing new; the lead is not woken to fill the floor.
            out.gaps[track] = "new work paused"
        elif "work" in out.holds:
            out.gaps[track] = out.holds["work"]
        elif open_prs >= cfg.max_open_prs:
            out.gaps[track] = f"{open_prs} open PRs: merging first"
        elif ready_unpr >= cfg.max_ready_unpr:
            out.gaps[track] = "CI budget"
        elif seats <= 0:
            out.gaps[track] = "cap"
        elif eligible_by_track.get(track, 0) == 0:
            # leadwake.allowed bounds these wakes (cooldown, busy features).
            out.gaps[track] = idle_reason(held_by_track.get(track, 0))
            out.wakes.append(("lead", "pool_under_floor", track))
        else:
            out.gaps[track] = "files claimed or dependencies pending"
    out.seats_free = seats
    return out


# Kinds that serve work already built: one queue across every feature.
FIFO_KINDS = ("tester", "fixer", "integrator", "principal")


def queue_key(t, kind):
    """Place in line inside a priority class. A task's priority is its slice
    order within its own feature (flow.py), meaningless across features: as
    the sort key it let every slice 1-3 reaching qa jump a slice 4 already
    waiting there (2026-11-14, logic.live_loops.ui-grid in qa for 2 h).
    Built work is served by arrival in its state; a negative priority (the
    nightly's fix tasks) still goes first. Engineers keep slice order so a
    feature's contract slices start before the slices that build on them."""
    prio = t["priority"] or 0
    if kind not in FIFO_KINDS:
        return prio, t["created"] or 0
    since = t.get("state_since") or t.get("updated") or t["created"] or 0
    return min(prio, 0), since


def idle_reason(held):
    """The gap of a track with nothing an engineer can start."""
    if not held:
        return "no eligible task"
    return f"no eligible task ({held} held: waits on another feature)"


def ready_feature_ids(tasks):
    """Features with a work slice integrating (ready, PR not yet open)."""
    return {t["feature_id"] or t["id"] for t in tasks
            if t["kind"] == "work" and t["state"] == "integrating"}


def store_deps_ok(t, by_id):
    for dep in t["depends_on"]:
        d = by_id.get(dep)
        if d is None or d["state"] not in ("integrating", "pr_open",
                                           "ci_fix", "merged"):
            return False
    return True


def finished_deps(t, by_id):
    """Ids of the tasks t depends on, directly or through other
    dependencies, that are integrating. Such a slice is finished and its
    engineer gone; it keeps its claim until the integrator runs, and the
    integrator waits for every sibling, t included. t is built on that
    slice's branch, so its claim must not refuse t: ui.mixer.sidechain.ui
    held the one file of ui-tests and neither could move (2026-11-12)."""
    seen, todo = set(), list(t.get("depends_on") or ())
    while todo:
        dep = todo.pop()
        if dep in seen or dep not in by_id:
            continue
        seen.add(dep)
        todo.extend(by_id[dep].get("depends_on") or ())
    return {d for d in seen if by_id[d]["state"] == "integrating"}


def holds_build_slot(root, worktree):
    """True when tools/build-slot.sh --list shows a holder or a waiter whose
    cwd is this worktree (the machine-wide lock lives under
    %LOCALAPPDATA%/sonora). A waiter counts: its build is the agent's work,
    and a run killed as stalled while its build sat in the queue never
    finished (2026-11-07)."""
    if not worktree:
        return False
    script = os.path.join(root, "tools", "build-slot.sh")
    try:
        out = subprocess.run([shell.bash(), script, "--list"], capture_output=True,
                             text=True, timeout=15).stdout
    except (OSError, subprocess.SubprocessError):
        return False
    return holder_in_list(out, worktree)


def _posix(path):
    """Both C:/x/y and /c/x/y (the shell's $PWD) become c:/x/y."""
    p = path.replace("\\", "/")
    m = re.match(r"^/([a-zA-Z])/(.*)$", p)
    p = f"{m.group(1)}:/{m.group(2)}" if m else p
    return p.lower() if re.match(r"^[a-zA-Z]:/", p) else p


# Task worktrees live under the daemon checkout; their builds are theirs,
# not the wake runs' that work in the checkout itself.
NESTED = "/.claude/worktrees/"


def holder_in_list(listing, worktree):
    want = _posix(worktree if re.match(r"^([a-zA-Z]:)?[\\/]", worktree)
                  else os.path.abspath(worktree))
    for line in listing.splitlines():
        if not line.startswith(("holds ", "waits ")):
            continue
        m = re.search(r"cwd=(.*?)\s+cmd=", line)
        cwd = m.group(1) if m else ""
        cwd = _posix(cwd)
        if cwd and (cwd == want or (cwd.startswith(want + "/") and
                                    not cwd.startswith(want + NESTED))):
            return True
    return False
