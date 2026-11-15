"""Close a live feature whose every slice is already on main (2026-11-14).

drivers.sync.clock merged as #614 (a squash) on 2026-11-09. The state wipe
of 2026-11-14 (#767) lost that, the lead proposed the feature again, and
the daemon re-planned it on the same sub-branches. Each engineer found its
branch byte-identical to main and reported "done" with the old commit, so
the slices went on to QA and integration with nothing to merge: contract
sat in `integrating`, impl in `qa` and tests `queued` for over 4 h, and two
stall resolvers could only say so. triage.on_main never fired: it is asked
only on a blocked "no commits" report, and it tests ancestry, which a
squash merge does not give.

A feature is stale when, with no run of its own in flight and no PR, every
live slice's branch carries files of its own and each of those files is
identical on origin/main. Then nothing is left to build or merge, and the
feature is closed with its slices. A slice whose branch is new (no file of
its own yet) or differs from main in any file keeps the feature open.
"""
from . import closed
from .forge import ForgeError

SWEEP_EVERY_S = 600.0
STATES = ("building", "qa", "integrating")
SLICE_STATES = ("queued", "building", "bugfix", "qa", "integrating")
WHY = ("already on main: every slice's branch matches origin/main "
       "(merged before, e.g. as a squash)")


def slice_on_main(forge, t):
    """True when t's branch wrote files and every one is as on main."""
    try:
        own = forge.changed_files(None, t["branch"])
        if not own:
            return False
        return forge.differs_from_main(t["branch"], own) == []
    except ForgeError:
        return False


def _running(o, ids):
    return any(r["task_id"] in ids for r in o.store.active_runs())


def stale(o, f):
    """The feature's live slices when they are all already on main."""
    if f.get("pr") or f["state"] not in STATES:
        return None
    ts = [t for t in o.store.feature_tasks(f["id"])
          if t["state"] not in ("merged", "closed")]
    if not ts or any(t["kind"] != "work" or t["state"] not in SLICE_STATES
                     for t in ts):
        return None
    if _running(o, {t["id"] for t in ts}):
        return None
    if all(slice_on_main(o.forge, t) for t in ts):
        return ts
    return None


def sweep(o, now):
    """Close the stale features, at most every SWEEP_EVERY_S. Returns
    their ids."""
    if now - getattr(o, "_stale_swept", float("-inf")) < SWEEP_EVERY_S:
        return []
    o._stale_swept = now
    done = []
    for f in o.store.features():
        ts = stale(o, f)
        if ts is None:
            continue
        closed.close_feature(o, f, WHY)
        o.store.event(ts[0]["id"], "stale_feature_closed",
                      f"{f['id']}: {', '.join(t['id'] for t in ts)}")
        done.append(f["id"])
    return done
