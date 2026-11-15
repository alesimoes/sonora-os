""""Done" in the daemon is checked against the catalogue (2026-11-14).

interchange.audio.export merged as #740 with partial=0 while its progress
item still said "Bounce-window exposure of lossy formats unverified"; a
re-plan architect then closed the follow-up as "closure recorded" and the
open part had no task anywhere. The coordinator had to finish five such
items by hand.

The catalogue is planning/progress.json on origin/main (tools/progress.py
owns the format). For a feature, the matching items are its id, its root's
id and their backlog_ids.

  * sweep (Flow.tick, every SWEEP_S): the tip of a chain that merged whole,
    or was closed as a closure, while a matching item is not `done` gets
    `partial` (tip and root) and the item's text as its open parts, so
    remainder.py offers and plans the rest. A merge is judged once the
    item's evidence cites its PR (the coordinator's progress update landed)
    or GRACE_S after it, whichever comes first.
  * closures (closures.route) and empty plans (remainder.ingest,
    replan.ingest) must cite the open item and say what they leave open.
    An empty plan that does not, or that lists open parts, is rejected (the
    architect writes it again); a closure that does not, or that lists open
    parts, is recorded but the feature stays partial, with a remainder.
"""
import json
import re

from . import feature_stamps

PATH = "planning/progress.json"
SWEEP_S = 900
GRACE_S = 24 * 3600
LAST = "catalogue:last"
TERMINAL = ("merged", "closed")
CLOSURE_NOTES = ("closure recorded", "remainder: nothing left to build",
                 "re-plan: nothing left to build")


def load(forge):
    """The catalogue on origin/main, or None when it cannot be read."""
    try:
        data = json.loads(forge.main_text(PATH) or "")
        return data if isinstance(data, dict) and data.get("fronts") else None
    except Exception:  # an unreadable catalogue never blocks the daemon
        return None


def _items(data):
    for front in data.get("fronts") or ():
        for module in front.get("modules") or ():
            yield from module.get("items") or ()


def _info(store, fid):
    try:
        return json.loads(store.get_meta(f"feature:{fid}", "{}"))
    except ValueError:
        return {}


def ids_of(store, fid):
    from .remainder import root_of
    out = []
    for x in (fid, root_of(fid)):
        out += [x, *map(str, _info(store, x).get("backlog_ids") or ())]
    return list(dict.fromkeys(out))


def optional(data, item):
    """tools/progress.py's rule (an `optional` item or a post-launch phase):
    optional work is never owed, so it never reopens a feature (2026-11-14:
    logic.loop_browser, mixassist.* would have come back as remainders)."""
    import progress   # tools/progress.py; tools/ is on sys.path with harness
    return progress.is_optional(data, {"phase": "", **item})


def open_items(data, ids):
    """[{id, status, text}] of the matching items not yet done."""
    want = set(ids)
    return [{"id": it["id"], "status": it.get("status"),
             "text": " ".join(x for x in (it.get("evidence"), it.get("note"))
                              if x) or it.get("title", "")}
            for it in _items(data)
            if it.get("id") in want and it.get("status") != "done"
            and not optional(data, it)]


def describe(rows):
    return "; ".join(f"{r['id']} ({r['status']}): {r['text']}" for r in rows)


def cites(text, ids):
    return [i for i in ids if re.search(
        r"(?<![\w.])" + re.escape(i) + r"(?![\w])", text or "")]


def open_parts(store, root):
    return store.get_meta(f"open_parts:{root}") or ""


def reopen(store, fid, text, why):
    """fid ended with work open: it and its root become partial, carrying
    `text` into the remainder's brief."""
    from .remainder import root_of
    root = root_of(fid)
    for x in dict.fromkeys((fid, root)):
        if store.get_feature(x) is not None:
            store.set_feature(x, partial=1)
    store.set_meta(f"open_parts:{root}", text[:2000])
    store.set_meta(f"catalogue:{fid}", "reopened")
    store.event(None, "catalogue_open", f"{fid}: {why}"[:400])


def cite(store, fid, item):
    """A closure or empty plan cited the item and found nothing open."""
    store.set_meta(f"closure_cite:{fid}", item)


# -- after the fact: the sweep ------------------------------------------------
def _is_closure(store, f):
    return any((t.get("note") or "").startswith(CLOSURE_NOTES)
               for t in store.feature_tasks(f["id"]))


def _cites_pr(rows, pr):
    return bool(pr) and any(re.search(rf"#{int(pr)}\b", r["text"])
                            for r in rows)


def judge(store, data, tip, now):
    """'settled', 'wait' or 'reopened' for a terminal, non-partial tip."""
    if tip["state"] == "closed" and not _is_closure(store, tip):
        return "settled"            # closed without merge: an owner call
    if store.get_meta(f"closure_cite:{tip['id']}"):
        return "settled"
    rows = open_items(data, ids_of(store, tip["id"]))
    if not rows:
        return "settled"
    if tip["state"] == "merged" and not _cites_pr(rows, tip.get("pr")) \
            and now - (feature_stamps.ended_at(tip) or now) < GRACE_S:
        return "wait"
    how = (f"merged as #{tip['pr']}" if tip["state"] == "merged"
           and tip.get("pr") else f"{tip['state']} as a closure")
    reopen(store, tip["id"], describe(rows),
           f"{how} but the catalogue still lists {describe(rows)}")
    return "reopened"


def _tips(store):
    from .remainder import chain, round_of
    for f in store.features():
        if not round_of(f["id"]):
            yield chain(store, f["id"])[-1]


def sweep(o, now):
    """Flow.tick: judge every chain tip that ended whole, once."""
    store = o.store
    if now - float(store.get_meta(LAST, 0) or 0) < SWEEP_S:
        return
    store.set_meta(LAST, now)
    data = load(o.forge)
    if data is None:
        return
    for tip in _tips(store):
        if tip["state"] not in TERMINAL or tip["partial"] \
                or store.get_meta(f"catalogue:{tip['id']}"):
            continue
        verdict = judge(store, data, tip, now)
        if verdict == "settled":
            store.set_meta(f"catalogue:{tip['id']}", verdict)


# -- at the time: closures and empty plans ------------------------------------
def empty_plan_errors(flow, fid, plan):
    """Why an empty plan of fid cannot close it; [] when it can."""
    data = load(flow.o.forge)
    rows = open_items(data, ids_of(flow.store, fid)) if data else []
    if not rows:
        return []
    c = plan.get("closure") if isinstance(plan.get("closure"), dict) else {}
    ids = [r["id"] for r in rows]
    errs = []
    if c.get("item") not in ids:
        errs.append(
            f"planning/progress.json on main still lists {describe(rows)}. "
            "An empty plan must cite that item and say what it leaves "
            f"open: \"closure\": {{\"item\": \"{ids[0]}\", "
            "\"open_parts\": [...]}")
    parts = c.get("open_parts")
    if not isinstance(parts, list):
        errs.append("closure.open_parts must list each open part you "
                    "found ([] when the item is complete on main)")
    elif parts:
        errs.append("closure.open_parts names work still open: plan it as "
                    "tasks, or finish blocked with needs_owner when only a "
                    "hardware run or an owner decision is left; an empty "
                    "plan cannot leave the item open")
    if not errs:
        cite(flow.store, fid, c["item"])
    return errs


def judge_closure(o, f, summary, parts):
    """closures.route: (item, verdict) for the report. A closure that cites
    the open item and lists nothing open closes it; any other leaves the
    feature partial with a remainder."""
    data = load(o.forge)
    rows = open_items(data, ids_of(o.store, f["id"])) if data else []
    if not rows:
        return None, "item done or not in the catalogue"
    cited = cites(summary, [r["id"] for r in rows])
    parts = [str(p) for p in parts or () if str(p).strip()]
    if cited and not parts:
        cite(o.store, f["id"], cited[0])
        return cited[0], "cited; nothing left open"
    why = (f"open parts: {'; '.join(parts)}" if parts else
           f"did not cite the open item ({describe(rows)})")
    reopen(o.store, f["id"], "; ".join(parts) or describe(rows),
           "closure " + why)
    return rows[0]["id"], "partial, remainder offered: " + why
