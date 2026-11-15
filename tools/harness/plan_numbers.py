"""Version numbers a plan needs, reserved when the plan is ingested.

A feature's numbers were reserved only from the `wants` it was opened with.
A plan that turned out to change kProtocolVersion or kFormatVersion
(ui.mixer.sidechain, 2026-11-12) had no reservation, so pre-pr.sh refused
the bump and the integrator was blocked round after round. The plan says
what it changes: a task's title, brief or accept lines naming the constant,
or a task's files naming the header that defines it.

plugins.host.editors (2026-11-14) named kProtocolVersion only in its wire
task's accept line, so nothing was reserved and its integrator would have
failed pre-pr round after round. Accept lines count now, and backfill()
reserves for a plan accepted before a rule like this one caught it.
"""
import fnmatch
import posixpath

from .forge import ForgeError
from .numbers import SOURCES

# kind -> (constant, the plan's "reserved" key)
KINDS = {
    "protocol": ("kProtocolVersion", "protocol"),
    "format": ("kFormatVersion", "formats"),
}


def _names_file(glob, path):
    """True when `glob` names `path` itself, not a whole directory of it."""
    return glob == path or (posixpath.basename(path) in glob
                            and fnmatch.fnmatchcase(path, glob))


def _tasks(plan):
    tasks = plan.get("tasks") if isinstance(plan, dict) else None
    return [t for t in tasks if isinstance(t, dict)] \
        if isinstance(tasks, list) else []


def needed(plan):
    """Kinds (protocol, format) the plan's tasks change."""
    out = []
    for kind, (const, _) in sorted(KINDS.items()):
        path = SOURCES[kind][0]
        for t in _tasks(plan):
            accept = t.get("accept")
            accept = [a for a in accept if isinstance(a, str)] \
                if isinstance(accept, list) else []
            text = "\n".join([str(t.get("title", "")),
                              str(t.get("brief", ""))] + accept)
            files = [g for g in t.get("files") or () if isinstance(g, str)]
            if const in text or any(_names_file(g, path) for g in files):
                out.append(kind)
                break
    return out


def reserve(store, owner, plan, seed_fn):
    """Reserve every needed kind for `owner` (a feature already holding one
    gets it back) and write the number into a plan that left it empty.
    Raises ForgeError when a seed cannot be read: never guess a number."""
    for kind in needed(plan):
        n = store.reserve(kind, owner, seed_fn(kind))
        res = plan.get("reserved")
        if not isinstance(res, dict):
            continue    # the schema check reports the shape
        key = KINDS[kind][1]
        if key == "formats":
            if isinstance(res.get(key), list) and not res[key]:
                res[key].append(n)
        elif res.get(key) is None:
            res[key] = n


BACKFILL_RETRY_S = 600.0   # a failed seed read is retried, not hammered


def missing(plan, reserved):
    """Store kinds (protocol, format) `plan` needs and `reserved`
    (Flow.reserved_for) lacks."""
    out = []
    for kind in needed(plan):
        have = reserved.get(KINDS[kind][1])
        if not have:    # None, or an empty formats list
            out.append(kind)
    return out


def backfill(flow, now, states):
    """Reserve what an accepted plan of a feature in `states` needs and does
    not hold, then show the number to its tasks and agents."""
    store = flow.store
    for f in store.features():
        fid = f["id"]
        if f["state"] not in states or not f["plan_path"]:
            continue
        kinds = missing(flow.accepted_plan(fid), flow.reserved_for(fid))
        if not kinds:
            continue
        key = f"numbers_retry:{fid}"
        if float(store.get_meta(key, "0") or 0) > now:
            continue
        try:
            for kind in kinds:
                store.reserve(kind, flow.owner(fid), flow.o.seed_fn(kind))
        except ForgeError as e:    # never guess a number
            store.set_meta(key, str(now + BACKFILL_RETRY_S))
            store.event(None, "reserve_failed", f"{fid}: {e}")
            continue
        res = flow.reserved_for(fid)
        store.set_feature(fid, protocol_no=res["protocol"])
        for t in store.feature_tasks(fid):
            if t["kind"] == "work":   # the integrator's prompt reads it here
                store.set_task(t["id"], protocol_no=res["protocol"])
        store.event(None, "numbers_backfilled",
                    f"{fid}: {', '.join(kinds)} -> {res}")
