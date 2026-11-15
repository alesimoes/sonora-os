"""The retro report: one markdown page, short enough to read in a minute.

Three sections, in the order a reader acts on them: changes on trial and
their verdict, recurring failures nobody has addressed yet (the proposals),
and rejected proposals whose failure is still coming back.
"""
import time

from . import retro, retro_ledger

DAY = 86400.0


def _when(ts):
    return time.strftime("%Y-%m-%d %H:%M", time.localtime(ts))


def render(log_dir, ledger, days=7, top=10, now=None):
    now = time.time() if now is None else now
    events = retro.read_events(log_dir, now - days * DAY, now)
    runs = retro.runs_in(events)
    clusters = retro.mine(events)
    out = [f"# Harness retro, last {days} days",
           "",
           f"{runs} runs launched; {sum(c['count'] for c in clusters.values())}"
           f" failure events in {len(clusters)} signatures. Generated "
           f"{_when(now)} by `tools/retro.py report`.",
           ""]

    trial = {k: v for k, v in ledger.items() if v.get("status") == "accepted"}
    out += ["## Changes on trial", ""]
    if not trial:
        out += ["None. Accept a proposal below once its change is merged "
                "(`tools/retro.py accept ID --note \"PR #...\"`).", ""]
    for sid, e in sorted(trial.items(), key=lambda kv: kv[1]["at"]):
        word, line = retro_ledger.verdict(e, log_dir, now)
        out.append(f"- **{word}** `{sid}` {e['signature']}: {line}. "
                   f"Change: {e.get('note', '')} ({_when(e['at'])}).")
    out.append("")

    fresh = [c for c in retro.recurring(clusters) if c["id"] not in ledger]
    out += ["## Recurring failures without a change yet", ""]
    if not fresh:
        out += ["None above the bar (2 tasks or 3 events).", ""]
    for c in fresh[:top]:
        tasks = sorted(c["tasks"])
        shown = ", ".join(tasks[:3]) + (" ..." if len(tasks) > 3 else "")
        out += [f"### `{c['id']}` {c['kind']}: {c['count']} events, "
                f"{len(tasks)} tasks",
                "",
                f"- Signature: {c['signature']}",
                f"- Example: {c['example']}",
                f"- Tasks: {shown}",
                f"- Seen {_when(c['first'])} to {_when(c['last'])}",
                f"- Rule likely lives in: {retro.where(c)}",
                ""]
    if len(fresh) > top:
        out += [f"{len(fresh) - top} more below the top {top}.", ""]

    again = [(sid, e) for sid, e in ledger.items()
             if e.get("status") == "rejected" and sid in clusters]
    out += ["## Rejected, still recurring", ""]
    if not again:
        out += ["None.", ""]
    for sid, e in again:
        out.append(f"- `{sid}` {e.get('signature')}: "
                   f"{clusters[sid]['count']} events this window. "
                   f"Rejected because: {e.get('why', '')}")
    out.append("")
    return "\n".join(out)
