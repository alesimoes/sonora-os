"""Why the scheduler did not launch a task this tick, in words.

2026-11-14: tasks in qa, queued and integrating sat for hours while the
stall alerts all read "scheduler gap: no eligible task", the gap of the
task's *track* (engineer floors). A qa task waits on the tester limit, a
queued one on a dependency, an integrator on a sibling; none of that is the
track's gap, and three principal stall resolvers were launched on the wrong
cause. scheduler.plan fills Plan.why with these texts; the supervisor
prints them. Pure: no I/O.
"""

HELD = "held until the feature it depends on merges"
BACKOFF = "backoff"


def _named(t):
    return f"{t['id']} ({t['state']})"


def dependency(t, by_id, done_states):
    """The first dependency that keeps an engineer from starting t."""
    for dep in t.get("depends_on") or ():
        d = by_id.get(dep)
        if d is None:
            return f"waits for dependency {dep} (not in the store)"
        if d["state"] not in done_states:
            return f"waits for dependency {_named(d)}"
    return None


def siblings_wait(t, sibs, done_states):
    """Why the feature's integrator does not launch on t."""
    if t.get("integrated"):
        return "integrated; the daemon is opening the PR"
    waiting = [s for s in sibs if s["state"] not in done_states]
    return "integrator waits for " + ", ".join(_named(s) for s in waiting)


def stands_for(rep):
    return f"the feature's run goes to {rep['id']}"


def claimed(holder):
    return f"files claimed by {holder}"


def limit(kind, have, cap):
    return f"{kind} limit {have}/{cap} reached"
