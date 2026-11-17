"""What was tried for each recurring failure, and whether it worked.

The gate that keeps the feedback loop honest (retro.py finds, this judges):

- accept ID: a rule, skill or harness change for that signature landed. The
  failure's rate per launched run over the BASELINE_DAYS before is stored.
- verdict: once MIN_RUNS runs have launched since, the rate after is compared
  with the baseline. A change is kept only when the rate fell; otherwise the
  report says to rethink it. A plausible diagnosis is not a result.
- reject ID: a proposal judged wrong or one that did not help. It stays in
  the ledger so the next round does not propose it again, and the report
  flags it if the failure keeps recurring.
"""
import json
import os
import time

from . import retro

BASELINE_DAYS = 7
MIN_RUNS = 30
KEEP_RATIO = 0.5     # the rate must at least halve to call it fixed
DAY = 86400.0


def load(path):
    try:
        with open(path, encoding="utf-8") as f:
            doc = json.load(f)
    except (OSError, ValueError):
        return {}
    return doc if isinstance(doc, dict) else {}


def save(path, ledger):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(ledger, f, indent=1, sort_keys=True)
    os.replace(tmp, path)


def rate(count, runs):
    return count / runs if runs else 0.0


def _cluster(log_dir, sid, now):
    events = retro.read_events(log_dir, now - 30 * DAY, now)
    return retro.mine(events).get(sid)


def accept(ledger, log_dir, sid, note, now=None):
    now = time.time() if now is None else now
    c = _cluster(log_dir, sid, now)
    if c is None:
        raise KeyError(f"{sid}: no such failure signature in the last 30 days")
    before = retro.read_events(log_dir, now - BASELINE_DAYS * DAY, now)
    count, runs = retro.count_of(before, sid), retro.runs_in(before)
    ledger[sid] = {"status": "accepted", "kind": c["kind"],
                   "signature": c["signature"], "at": now, "note": note,
                   "baseline": {"count": count, "runs": runs,
                                "rate": rate(count, runs)}}
    return ledger[sid]


def reject(ledger, log_dir, sid, why, now=None):
    now = time.time() if now is None else now
    prev = ledger.get(sid) or {}
    c = _cluster(log_dir, sid, now) or {}
    ledger[sid] = {**prev, "status": "rejected", "at": now, "why": why,
                   "kind": prev.get("kind") or c.get("kind"),
                   "signature": prev.get("signature") or c.get("signature")}
    return ledger[sid]


def verdict(entry, log_dir, now=None):
    """(word, line): measuring | keep | partial | rethink."""
    now = time.time() if now is None else now
    after = retro.read_events(log_dir, entry["at"], now)
    runs = retro.runs_in(after)
    sid = retro.sig_id(entry["signature"])
    count = retro.count_of(after, sid)
    base = entry.get("baseline") or {}
    b = base.get("rate", 0.0)
    a = rate(count, runs)
    if runs < MIN_RUNS:
        return "measuring", f"{runs}/{MIN_RUNS} runs since; {count} seen"
    line = (f"rate {b:.3f} -> {a:.3f} per run "
            f"({base.get('count', 0)}/{base.get('runs', 0)} before, "
            f"{count}/{runs} after)")
    if count == 0 or (b > 0 and a <= b * KEEP_RATIO):
        return "keep", line
    if a < b:
        return "partial", line
    return "rethink", line
