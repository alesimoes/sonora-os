"""Remainders parked for a hardware run, and when they come back (2026-11-14).

Owner 2026-11-13: hardware-only validations wait until the product is
complete. The first version parked a root forever on ANY blocked wake of its
chain with a hardware cause, with no expiry and no look at what was left:
ui.mixer.io's remainder plan (wake-architect-plan_request-ui.mixer.io.rest-46)
was blocked as hardware while its own note said "Still open: aux/Master
inserts ...", UI work, and nothing would ever plan it.

Now:
  * only a remainder's own plan wake parks (event plan_request on a
    `.rest`/`.restN` feature, blocked with the hardware cause);
  * the lead's prompt lists what that wake said is left, not only the id;
  * a later merge that touches the feature (a feature of the same chain or
    sharing a backlog id merged after the block) ends the parking: the wake
    is closed and the remainder is planned again, with a brief that says to
    plan every software part and leave out only the hardware run
    (remainder.plan_lines);
  * PARK_TTL_S ends it too, but only when the wake's note lists a software
    part (park_note). A hardware-only remainder re-planned every 72 h would
    spend an architect run each time only to park again; it waits for a
    merge (owner 2026-11-13: hardware validations wait until the product is
    complete);
  * a merge is read from the feature's merged_at (feature_stamps), never
    `updated`, which every write stamps.
"""
import json

from . import blockinfo, feature_stamps, owner_route, park_note

PARK_TTL_S = 72 * 3600
RECHECK_WHY = "hardware parking re-checked"


def _root_of(fid):
    from .remainder import root_of
    return root_of(fid)


def _is_rest(fid):
    from .remainder import round_of
    return round_of(fid) > 0


def wakes(store):
    """Blocked remainder-plan wakes with the hardware cause."""
    return [w for w in store.tasks(kind="wake")
            if w["state"] == "blocked" and w.get("event") == "plan_request"
            and _is_rest(w.get("feature_id"))
            and blockinfo.cause_of(w) == owner_route.HARDWARE]


def roots(store):
    return {_root_of(w["feature_id"]) for w in wakes(store)}


def rows(store, track=None):
    """[(root, what the wake said is left)] for the lead's prompt."""
    out = []
    for w in wakes(store):
        root = store.get_feature(_root_of(w["feature_id"]))
        if root is None or (track and root["track"] != track):
            continue
        out.append((root["id"], " ".join((w.get("note") or "").split())))
    return sorted(out)


def _ids(store, fid):
    try:
        info = json.loads(store.get_meta(f"feature:{fid}", "{}"))
    except ValueError:
        info = {}
    return {fid, _root_of(fid), *map(str, info.get("backlog_ids") or ())}


def touched_since(store, w):
    """Another feature (not a link of this chain, whose rows the daemon
    rewrites itself) that merged after w was blocked and shares a backlog
    id with the chain."""
    root = _root_of(w["feature_id"])
    mine = _ids(store, root) | _ids(store, w["feature_id"])
    for f in store.features():
        if (feature_stamps.merged_at(f) or 0) <= w["updated"] \
                or _root_of(f["id"]) == root:
            continue
        if _ids(store, f["id"]) & mine:
            return f["id"]
    return None


def expired(w, now):
    """Past the TTL with a software part left in the wake's note."""
    return now - w["updated"] >= PARK_TTL_S \
        and bool(park_note.software_parts(w.get("note")))


def recheck(flow, now):
    """Tick: end parkings a merge touched, or expired ones with software
    left, and plan the remainder again."""
    store = flow.store
    for w in wakes(store):
        by = touched_since(store, w)
        if by is None and not expired(w, now):
            continue
        why = f"merge of {by}" if by else f"{PARK_TTL_S // 3600} h passed"
        store.set_task(w["id"], state="closed",
                       note=f"{RECHECK_WHY} ({why}); was: {w.get('note')}")
        store.event(w["id"], "remainder_unparked", f"{w['feature_id']}: {why}")
        f = store.get_feature(w["feature_id"])
        if f is not None and f["state"] not in ("merged", "closed"):
            flow.request_plan(f, now)
