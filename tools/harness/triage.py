"""Triage of an agent's `blocked` result (owner 2026-11-08).

18 tasks sat blocked for hours for harness reasons, not code. Each class
below is recognised from the result text and acted on by the daemon, so no
human has to look:

  infra     broker down / WinError 10061, a command limit hit waiting on
            tools/build-slot.sh, a build that never left the lock's queue
            (unless the note also reports a failure), docker engine
            errors -> requeue with backoff, at most INFRA_MAX times, then
            blocked with cause infra and the lead told
  nocommit  "No commits between main and <branch>" -> close as already on
            main when the task's files are there, else requeue once
  scope     the work is green (accept, tests, QA or "functionally green"),
            blocked only on files outside its claim -> the claim is widened
            with every path named and the task goes to QA. A path another
            live feature holds is widened too: the edit is already made,
            and claims serialise the next engineer/integrator launch
            (claim_for at launch time), so holding the task gained nothing
            (2026-11-08: interchange.stems sat blocked 3 h because one of
            six paths, a one-line test_control.cpp hunk, was held). A report
            that names no path still wakes the architect and requeues.
  decided   the agent reported blocked on a question that a `decision` or
            `answer` in its mailbox already settles (the lead answered in
            the run's last minute and the run ended without acting on it)
            -> requeued once with the decision in the note
  handfixed (sweep only) a commit landed on the task's branch after it
            blocked, and it is not the daemon's WIP checkpoint: somebody
            (a stall resolver, the coordinator) finished the slice by hand
            -> QA, which judges it. 2026-11-08: native.tuner.docs and
            plugins.stock.docs were completed on their branches and asked
            to be moved, nobody listened, and each feature's integrator
            waited 4 h on the blocked sibling (scheduler.py, DONE_STATES).
  (the janitor 'container running' retry lives in blockinfo.)

`classify` is pure; `handle` applies the action and returns True when it
dealt with the result (the caller then does not block)."""
import fnmatch
import json
import re

RETRY_S = 300.0        # first infra backoff; doubles per retry
RETRY_MAX_S = 3600.0
PLAN_WAIT_S = 900.0    # a scope requeue waits for the architect this long
LIVE_OTHER = ("queued", "building", "bugfix", "qa", "integrating",
              "pr_open", "ci_fix", "designing")
DECISION_TYPES = ("decision", "answer")

_INFRA = re.compile(
    r"WinError 10061|broker (is )?(unreachable|down)|connection refused"
    r"|10[- ]minute (command )?(limit|timeout)|command (time ?limit|timed out)"
    r".{0,80}build-slot|build-slot.{0,120}(time ?limit|timed? ?out|10 min)"
    # `timeout N tools/build-slot.sh ...` killed: rc=124 / "Terminated" come
    # a sentence or two after the command (loop_takes.tests r1429, 2026-11-09).
    r"|(build-slot|micro-build).{0,400}(\brc\s*=\s*124\b|\bTerminated\b"
    r"|\btool (cap|limit)\b)"
    r"|(docker|container) (engine|daemon)[^.\n]{0,40}(error|not running|"
    r"unreachable|unavailable)|cannot connect to the docker daemon"
    r"|error during connect.{0,60}docker", re.I | re.S)
# The build never started: it sat in the machine-wide lock's queue
# behind other agents' builds (ampcab.artist_tone.tests and
# logic.chords.tests, 2026-11-14: blocked "other", nobody retried them and
# both features' integrators waited hours).
_LOCK_WAIT = re.compile(
    r"\b(waited|waiting|queued|stuck|sat)\s+(on|behind|in|for)\s+(the\s+)?"
    r"(heavy|machine(-wide)?|build)[- ](build[- ])?(lock|slot)"
    r"|build-slot (queue|lock)\b.{0,120}\bnever (started|ran)", re.I | re.S)
# A note that waited on the lock AND reports a failure is that failure: a
# retry only fails again (review of #801: "3 tests failed ... the second
# run waited on the build lock" was requeued as infra).
_FAILURE = re.compile(
    r"\b\w*tests?\w*\b[^.;\n]{0,40}\bfail(s|ed|ing|ures?)?\b"
    r"|\b(build|compil\w*|link\w*)\s+(failed|fails|error)"
    r"|\berror\s*:|\berror C\d{4}\b|\bLNK\d{4}\b"
    r"|\bundefined reference\b|\bunresolved external\b|\bno member\b"
    r"|\bdoes not (include|add|link|wire|register)\b"
    r"|\bnot (wired|registered|included)\b"
    r"|\bmissing (wiring|include|target|link)\b", re.I)
INFRA_MAX = 3          # infra retries before the block stays for the lead
_NOCOMMIT = re.compile(r"no commits between\s+\S*main\b", re.I)
_ACCEPT_OK = re.compile(
    r"accept(ance)?[^.\n]{0,40}\b(pass(es|ed|ing)?|green|ok)\b", re.I)
# The same news in an engineer's own words: "functionally green per
# tester-113", "tests pass", "QA passed", "code is green", "ctest ... Passed".
_GREEN = re.compile(
    r"\b(functionally|code(-wise)?|tests?|tester-?\d*|qa|ctest|build)\b"
    r"[^.\n]{0,60}\b(pass(es|ed|ing)?|green|ok)\b", re.I)
# "Work is complete at 6923c036 but ...": done in the engineer's own words
# (daw.model.session_mgmt.ui, 2026-11-09). QA still judges it.
_COMPLETE = re.compile(
    r"\b(work|slice|code|feature|task)\s+(is\s+)?(complete|done|finished)\b",
    re.I)
# "need the plan to add those two files to this task": what is left is the
# claim, nothing else (time.elastic.engine, 2026-11-09: 9 h blocked).
_PLAN_ADD = (r"\b(needs?|asks?|wants?)\s+the\s+plan\s+to\s+add\b"
             r"|\bplan\s+(must|has\s+to|needs\s+to)\s+add\b")
# The tester failed on scope and nothing else.
_SCOPE_ONLY = re.compile(
    r"\b(fail(ed|s)?|blocked)\s+(only\s+)?on\s+(a\s+|the\s+)?scope\b"
    r"|\bscope(\s+(decision|finding|issue))?\s+only\b|" + _PLAN_ADD, re.I)
_SCOPE = re.compile(r"\b(scope|outside (its|my|the|our) claim|"
                    r"not in (its|my|the) claim|outside (its|my|the) files|"
                    r"files? outside|unclaimed files?)|" + _PLAN_ADD, re.I)
_PATH = re.compile(r"[\w.+-]+(?:/[\w.+-]+)+")
_MARK = re.compile(r"\[triage:(\w+) (\d+)\]")


def classify(role, summary):
    s = summary or ""
    if _INFRA.search(s) or (_LOCK_WAIT.search(s)
                            and not _FAILURE.search(s)):
        return "infra"
    if _NOCOMMIT.search(s):
        return "nocommit"
    if role == "engineer" and _SCOPE.search(s) and (
            _ACCEPT_OK.search(s) or _GREEN.search(s) or _SCOPE_ONLY.search(s)
            or _COMPLETE.search(s)):
        return "scope"
    return None


def count(note, cls):
    """How many times this class already acted, from the task's note."""
    for c, n in _MARK.findall(note or ""):
        if c == cls:
            return int(n)
    return 0


def mark(note, cls, n):
    base = _MARK.sub("", note or "").strip()
    others = " ".join(f"[triage:{c} {k}]" for c, k in _MARK.findall(note or "")
                      if c != cls)
    return " ".join(x for x in (base, others, f"[triage:{cls} {n}]") if x)


def paths_in(summary):
    seen = []
    for p in _PATH.findall(summary or ""):
        p = p.rstrip(".,;:")   # "..., test_control.cpp." ends a sentence
        if "." in p.rsplit("/", 1)[-1] and p not in seen:
            seen.append(p)
    return seen


def _requeue(o, t, now, why, cls, delay, note=None):
    n = count(t.get("note"), cls) + 1
    o.store.set_task(t["id"], not_before=now + delay,
                     note=mark(note if note is not None else t.get("note"),
                               cls, n))
    o.store.event(t["id"], "triage_" + cls, why[:200])


def infra_spent(t):
    """The task already had its INFRA_MAX infra retries."""
    return count(t.get("note"), "infra") >= INFRA_MAX


def _infra_give_up(o, t, why):
    """Block for good with cause infra. The mark stays in the note: advance
    resets attempts, so only the mark counts the retries and keeps the
    hourly sweep from reviving it. The lead is told: the machine needs a
    look."""
    n = count(t.get("note"), "infra")
    o._block(t, mark(f"infra retries spent ({n}): {why}", "infra", n),
             cause="infra")
    o.store.event(t["id"], "triage_infra_spent", why[:200])
    o._tell("lead", "task_blocked",
            {"task": t["id"], "cause": "infra", "retries": n,
             "why": why[:400]}, feature=t.get("feature_id"), task=t["id"])


def _infra(o, t, why, now):
    if infra_spent(t):
        _infra_give_up(o, t, why)
        return
    n = count(t.get("note"), "infra")
    _requeue(o, t, now, why, "infra", min(RETRY_S * 2 ** n, RETRY_MAX_S))


def on_main(o, t, data):
    """The task's work is already on origin/main: every file is there and
    a commit the engineer reported (if any) is in main's history."""
    files = t.get("files") or []
    if not files:
        return False
    try:
        if not all(o.forge.main_files(f) for f in files):
            return False
        sha = (data or {}).get("commit")
        return not sha or bool(o.forge.is_ancestor(sha, "origin/main"))
    except Exception:  # noqa: BLE001 - unknown is not "on main"
        return False


def _nocommit(o, t, why, data, now):
    if on_main(o, t, data):
        o._release(t)
        o.store.advance(t["id"], "closed", note="already on main")
        o.store.event(t["id"], "triage_nocommit", "closed: already on main")
        return True
    if count(t.get("note"), "nocommit") >= 1:
        return False
    _requeue(o, t, now, why, "nocommit", 0,
             note="No commits reached main from the previous run; commit "
                  "your work on the branch and push it.")
    return True


def held_elsewhere(o, t, paths):
    """Live tasks of other features whose files meet `paths`: 'path (task)'."""
    out = []
    same = t.get("feature_id")
    for x in o.store.tasks():
        if x["id"] == t["id"] or x["kind"] != "work" \
                or x["state"] not in LIVE_OTHER:
            continue
        if same is not None and x.get("feature_id") == same:
            continue
        for p in sorted(set(x.get("files") or []) & set(paths)):
            out.append(f"{p} ({x['id']})")
    return out


def out_of_claim(o, t):
    """Paths the task's branch changed that none of its claim globs cover;
    None when the forge cannot tell. An agent's report abbreviates paths
    ("scenes/save_as_template.cpp", bare file names): widened as written they
    matched nothing and QA bounced the slice on scope again."""
    diff_of = getattr(o.forge, "changed_files", None)
    if diff_of is None or not t.get("branch"):
        return None
    try:
        changed = diff_of(t.get("start_from"), t["branch"])
    except Exception:  # noqa: BLE001 - unknown, fall back to the report
        return None
    if changed is None:
        return None
    globs = t.get("files") or []
    return [p for p in changed
            if not any(fnmatch.fnmatchcase(p, g) for g in globs)]


def _widen(o, t, paths):
    if paths:
        o.store.set_task(t["id"], files=list(t.get("files") or []) + paths)


def _scope(o, t, why, now):
    diff = out_of_claim(o, t)
    paths = diff if diff is not None else [
        p for p in paths_in(why) if p not in (t.get("files") or [])]
    if paths or diff is not None:
        held = held_elsewhere(o, t, paths)
        _widen(o, t, paths)
        o.store.advance(t["id"], "qa", note=(
            "claim widened: " + ", ".join(paths) if paths
            else "nothing on the branch is outside the claim"))
        o._release(t)
        o.store.event(t["id"], "triage_scope", "widened " + ", ".join(paths)
                      + ("; also held by: " + ", ".join(held) if held else ""))
        o._tell("lead", "task_done", {"task": t["id"]},
                feature=t["feature_id"], task=t["id"])
        return True
    if count(t.get("note"), "scope") >= 3:
        return False
    o._ensure_wake("architect", "plan_change", t["id"],
                   feature=t.get("feature_id"),
                   body={"task": t["id"], "files": paths, "why": why[:400]})
    _requeue(o, t, now, why, "scope", PLAN_WAIT_S)
    return True


def decisions_for(o, t):
    """`decision`/`answer` messages in the mailbox of the task's agent (an
    engineer's name is its task's, so every message there is about it)."""
    mail_for = getattr(o.broker, "mail_for", None)
    if mail_for is None:
        return []
    out = []
    for name in sorted({t.get("cur_name"), t.get("eng_name")} - {None}):
        try:
            msgs = mail_for(name)
        except Exception:  # noqa: BLE001 - the broker may be stopping
            continue
        out += [m for m in msgs if m.get("type") in DECISION_TYPES]
    return out


def _decided(o, t, why, now):
    if count(t.get("note"), "decided") >= 1:
        return False
    msgs = decisions_for(o, t)
    if not msgs:
        return False
    lines = []
    for m in msgs:
        body = m.get("body")
        text = body if isinstance(body, str) else json.dumps(body, sort_keys=True)
        lines.append(f"- {m.get('type')} from {m.get('from')}: {text[:600]}")
    _requeue(o, t, now, why, "decided", 0, note=(
        "You reported blocked on a question that was already answered in "
        "your mailbox; act on it:\n" + "\n".join(lines)))
    o.store.event(t["id"], "triage_decided", f"{len(msgs)} decision(s) in the mailbox")
    return True


def blocked_at(o, t):
    """When the task last entered `blocked`, from the state events."""
    for e in o.store.events(t["id"], kind="state", limit=10):
        if "->blocked" in (e.get("detail") or ""):
            return e.get("ts")
    return None


def hand_fixed(o, t):
    """The branch tip, when it was committed after the block by a hand
    other than the daemon's WIP checkpoint (heartbeat.wip_checkpoint commits
    whatever a dead run left, which proves nothing)."""
    if t["kind"] != "work" or not t.get("branch"):
        return None
    tip_of = getattr(o.forge, "branch_tip", None)
    if tip_of is None:
        return None
    try:
        tip = tip_of(t["branch"])
    except Exception:  # noqa: BLE001 - an unreadable branch is not a fix
        return None
    at = blocked_at(o, t)
    if not tip or at is None or tip["ts"] <= at:
        return None
    if (tip.get("subject") or "").startswith("WIP:"):
        return None
    return tip


def _sync_pushed_fix(o, t, tip):
    """A fix pushed from another worktree reaches the local branch, which
    the tester and the integrator work from. (ok, why)."""
    if tip.get("ref") != "origin":
        return True, ""
    sync = getattr(o.forge, "sync_local", None)
    if sync is None:
        return False, "this forge cannot sync the local branch"
    try:
        return sync(t["branch"])
    except Exception as e:  # noqa: BLE001 - git failed: leave it blocked
        return False, str(e)[:200]


def handfixed(o, t, tip):
    """Hand the hand-fixed slice to QA, which verifies the accept."""
    sha, subject = tip["sha"][:8], (tip.get("subject") or "")[:120]
    ok, why = _sync_pushed_fix(o, t, tip)
    if not ok:
        # QA on a local branch without the fix would judge the old code.
        o.store.event(t["id"], "triage_handfixed_unsynced",
                      f"{sha} on origin/{t['branch']}: {why}"[:200])
        return False
    # A hand fix often reaches past the slice's globs; QA must not bounce
    # it on scope for that (daw.model.session_mgmt.ui, 2026-11-09).
    extra = out_of_claim(o, t) or []
    _widen(o, t, extra)
    o.store.advance(t["id"], "qa", note=f"hand-fixed after the block: "
                    f"{sha} {subject}")
    o._release(t)
    o.store.event(t["id"], "triage_handfixed", f"{sha} {subject}" + (
        "; claim widened: " + ", ".join(extra) if extra else ""))
    o._tell("lead", "task_done", {"task": t["id"]},
            feature=t["feature_id"], task=t["id"])
    return True


def handle(o, t, role, why, data, now):
    cls = classify(role, why)
    if cls == "infra":
        _infra(o, t, why, now)
        return True
    if cls == "nocommit":
        return _nocommit(o, t, why, data, now)
    if cls == "scope" and t["kind"] == "work":
        return _scope(o, t, why, now)
    if t["kind"] == "work" and _decided(o, t, why, now):
        return True
    return False
