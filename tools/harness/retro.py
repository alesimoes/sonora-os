"""The harness's feedback loop: which failures keep coming back.

Every rule in CLAUDE.md and .claude/rules dated "owner, <day>" is a lesson
someone noticed by hand in the daemon's runs. This module does the noticing:
it reads the event log (planning/orchestrator/events*.jsonl), folds each
failure event into a signature (numbers, ids, paths and shas taken out), and
ranks the signatures that recur across tasks. retro_ledger.py then keeps what
was tried for each one and whether the rate fell after the change landed.

Read-only over the log; nothing here edits a rule or a skill. A proposal is
turned into an edit by a person or an agent, through a PR, as before.
"""
import hashlib
import json
import os
import re

# Failure events, and where the rule that prevents each kind usually lives.
FAILURE_KINDS = {
    "run_failed": "the role's agent file (.claude/agents/<role>.md) or the "
                  "skill its brief names",
    "plan_invalid": "architect: .claude/agents/architect.md, skill plan-task, "
                    "planning/plans/TEMPLATE.md",
    "pre_pr_failed": "CLAUDE.md 'Before opening a PR' and tools/pre-pr.sh",
    "launch_failed": "harness-engineer: tools/harness/launcher.py",
    "claim_denied": "lead dispatch (disjoint files per slice), "
                    ".claude/agents/lead.md",
    "pr_open_failed": "harness-engineer: PR opening in tools/harness",
    "closures_pr_failed": "harness-engineer: closures in tools/harness",
    "escalated": "slice grading, .claude/rules/agents-and-models.md",
    "ci_red": "the owner of the paths (.claude/routing.toml [paths])",
    "feature_blocked": "lead / architect: the plan's dependencies",
    "stall_resolver": "harness-engineer: stall_check.py / stall_resolver.py",
}
RUN_KIND = "launched"
MAX_SIG = 140

_SUBS = (
    (re.compile(r"(?:[A-Za-z]:)?[/\\]?[\w.-]+(?:[/\\][\w.@-]+)+"), "<path>"),
    (re.compile(r"\b[0-9a-f]{7,40}\b"), "<sha>"),
    (re.compile(r"\(#\d+\)"), ""),
    (re.compile(r"\d+"), "#"),
    (re.compile(r"\s+"), " "),
)


def _text(detail):
    """Claim denials carry JSON: keep the area (top two path segments) so
    'ui/qt held by another engineer' groups, not every file."""
    if isinstance(detail, str):
        try:
            parsed = json.loads(detail)
        except ValueError:
            return detail
    else:
        parsed = detail
    if isinstance(parsed, list) and parsed and isinstance(parsed[0], dict) \
            and "path" in parsed[0]:
        areas = sorted({"/".join(str(d.get("path", "")).split("/")[:2])
                        for d in parsed if isinstance(d, dict)})
        return "held by another run: " + ", ".join(areas)
    return detail if isinstance(detail, str) else json.dumps(parsed)


def signature(kind, detail):
    text = _text(detail).strip().lower()
    keep_area = text.startswith("held by another run: ")
    for rx, rep in _SUBS:
        if keep_area and rep == "<path>":
            continue
        text = rx.sub(rep, text)
    return f"{kind}: {text.strip()[:MAX_SIG]}"


def sig_id(sig):
    return hashlib.sha1(sig.encode("utf-8")).hexdigest()[:8]


def event_files(log_dir):
    """events.jsonl and its rotations (events.N.jsonl), oldest first."""
    try:
        names = os.listdir(log_dir)
    except OSError:
        return []
    rot = []
    for n in names:
        p = n.split(".")
        if len(p) == 3 and p[0] == "events" and p[2] == "jsonl" \
                and p[1].isdigit():
            rot.append((int(p[1]), os.path.join(log_dir, n)))
    files = [p for _, p in sorted(rot)]
    cur = os.path.join(log_dir, "events.jsonl")
    if os.path.exists(cur):
        files.append(cur)
    return files


def read_events(log_dir, since=0.0, until=None):
    out = []
    for p in event_files(log_dir):
        try:
            with open(p, encoding="utf-8") as f:
                for ln in f:
                    try:
                        e = json.loads(ln)
                    except ValueError:  # a torn last line after a crash
                        continue
                    ts = e.get("ts") if isinstance(e, dict) else None
                    if not isinstance(ts, (int, float)) or ts < since:
                        continue
                    if until is not None and ts >= until:
                        continue
                    out.append(e)
        except OSError:
            continue
    return out


def runs_in(events):
    return sum(1 for e in events if e.get("kind") == RUN_KIND)


def mine(events):
    """{sig_id: cluster} for every failure signature in `events`."""
    clusters = {}
    for e in events:
        kind = e.get("kind")
        if kind not in FAILURE_KINDS:
            continue
        sig = signature(kind, e.get("detail", ""))
        c = clusters.setdefault(sig_id(sig), {
            "id": sig_id(sig), "kind": kind, "signature": sig, "count": 0,
            "tasks": set(), "first": e["ts"], "last": e["ts"],
            "example": str(e.get("detail", ""))[:300]})
        c["count"] += 1
        if e.get("task_id"):
            c["tasks"].add(e["task_id"])
        c["first"] = min(c["first"], e["ts"])
        c["last"] = max(c["last"], e["ts"])
    return clusters


def recurring(clusters, min_tasks=2, min_count=3):
    """Clusters worth a rule: seen on several tasks or many times. A
    one-off is noise; ranking is by tasks touched, then occurrences."""
    keep = [c for c in clusters.values()
            if len(c["tasks"]) >= min_tasks or c["count"] >= min_count]
    return sorted(keep, key=lambda c: (-len(c["tasks"]), -c["count"],
                                       c["signature"]))


# wake-<role>-<why, with an underscore>-...; the role may hold dashes.
_WAKE = re.compile(r"^wake-([a-z]+(?:-[a-z]+)*)-[a-z]+_[a-z_]+-")


def where(cluster):
    """Where the preventing rule lives. Wake runs name their role in the
    task id (wake-architect-plan_request-...): point at that agent file."""
    if cluster["kind"] == "run_failed":
        roles = {m.group(1) for t in cluster["tasks"]
                 for m in [_WAKE.match(t)] if m}
        if len(roles) == 1:
            return f".claude/agents/{roles.pop()}.md and the skills it uses"
    return FAILURE_KINDS[cluster["kind"]]


def count_of(events, sid):
    return sum(1 for e in events if e.get("kind") in FAILURE_KINDS
               and sig_id(signature(e["kind"], e.get("detail", ""))) == sid)
