"""A supervisor alert that keeps coming back gets an agent (2026-11-14).

PR #769's conflict alerted "has no integrator for Nh" every hour for about
8 h and nothing else happened: check_prs only notifies, and the stall
resolver watches building/integrating tasks, not a PR task in `ci_fix` or
`blocked`. Here an alert of check_prs that has stood for `escalate_after_s`
and was raised again since is handed to the stall resolver: one
principal-engineer run per feature, on its model ladder, within its cap and
its once-per-`stall_alert_s` bound (stall_resolver.resolve). Tasks that wait
on the owner or on a hardware run are left alone.
"""
from . import blockinfo, owner_route, stall_resolver

CHECKS = ("prs",)


def _task_of(sv, alert):
    _, _, tid = alert.id.partition(":")
    t = sv.o.store.get_task(tid) if tid else None
    if t is None or t["kind"] != "work" or not t.get("feature_id"):
        return None
    if t["state"] in ("merged", "closed") or blockinfo.waits_on_owner(t):
        return None
    if t["state"] == "blocked" and \
            blockinfo.cause_of(t) == owner_route.HARDWARE:
        return None
    return t


def repeated(sv, now):
    """[(task, age)] behind alerts standing past the bound, raised again."""
    after = sv.th.escalate_after_s
    rows = []
    for a in list(sv.alerts.cur.values()):
        if a.check not in CHECKS or a.id not in sv.alerts.seen() \
                or a.count < 2 or now - a.since < after:
            continue
        t = _task_of(sv, a)
        if t is not None:
            rows.append((t, now - a.since))
    return rows


def escalate_repeats(sv, now):
    rows = repeated(sv, now)
    if rows:
        stall_resolver.resolve(sv, now, rows)
