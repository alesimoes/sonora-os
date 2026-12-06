"""A branch held by a stale worktree no longer blocks its feature forever.

2026-11-14: PR #769 (feat/time.varispeed) sat CONFLICTING for about 8 h.
Every integrator launch failed with "git worktree add: 'feat/time.varispeed'
is already used by worktree at C:/source/sound/.claude/worktrees/tv-int" (a
checkout left by a hand integration), the daemon spent its three relaunches,
escalated, and the supervisor re-sent "no integrator for Nh" every hour.

On that error the holder is looked at. Clean, its HEAD on origin and no live
run in it: nothing can be lost, so it is removed (`git worktree remove`,
never --force) and the task relaunches on the next tick without spending an
attempt. A live run in it, or a locked worktree (`git worktree list
--porcelain` says `locked`: a live Claude Code agent's worktree), or a git
call that timed out: the task waits and retries. The main checkout (the
owner's) is never removed nor offered for removal: the task is blocked
saying so. Anything else (uncommitted or unpushed work, a failed removal):
the task is blocked with the exact path and the reason, so a fixer or the
stall resolver can act. No note ever suggests --force.
"""
import os
import re
import subprocess

from . import proctree, wt_orphan

_HELD = re.compile(r"'(?P<branch>[^']+)' is already (?:used by worktree|"
                   r"checked out) at '?(?P<path>[^'\r\n]+?)'?\s*$", re.M)
BUSY_RETRY_S = 300
IN_USE = "a live run works in it"
LOCKED = "it is a locked worktree (a live agent's)"
MAIN = "main"
TIMED_OUT = "git timed out"
# A hung git (a credential prompt, a stuck fetch) must not stall the daemon
# tick; a slow one is retried on a later tick instead.
GIT_TIMEOUT_S = 120
_WAIT = (IN_USE, LOCKED, TIMED_OUT)


class BranchHeld(RuntimeError):
    """`git worktree add` refused: another worktree has the branch."""

    def __init__(self, branch, path, stderr):
        super().__init__("git worktree add: " + stderr)
        self.branch, self.path = branch, path


def holder_of(stderr):
    """(branch, path) git names as the branch's holder, else None."""
    m = _HELD.search(stderr or "")
    return (m.group("branch"), m.group("path").strip()) if m else None


def run_git(args, cwd, timeout=GIT_TIMEOUT_S):
    """subprocess.run's own timeout kills git but then waits for the pipes,
    which a child (git-remote-https, an alias's shell) still holds: the
    whole tree is killed and the wait for the pipes is bounded too. git
    gets a process group of its own: in ours, kill_tree could only signal
    git itself and the alias's shell outlived the call (CI's leftover
    `sleep 30`, 2026-12-06)."""
    p = subprocess.Popen(["git", "-C", cwd, *args], stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, text=True,
                         start_new_session=(os.name == "posix"))
    try:
        out, err = p.communicate(timeout=timeout)
        return subprocess.CompletedProcess(args, p.returncode, out, err)
    except subprocess.TimeoutExpired:
        proctree.kill_tree(p.pid)
        p.kill()
        try:
            p.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            pass
        return subprocess.CompletedProcess(
            args, 124, "", f"{TIMED_OUT} after {timeout} s")


def same_path(a, b):
    def norm(p):
        return os.path.normcase(os.path.realpath(p.replace("\\", "/")))
    return bool(a and b) and norm(a) == norm(b)


def busy(store, path):
    return any(same_path(r.get("worktree"), path)
               for r in store.active_runs())


def _entries(porcelain):
    """[[line, ...]] per worktree of `git worktree list --porcelain`."""
    return [b.splitlines() for b in re.split(r"\r?\n\s*\r?\n", porcelain)
            if b.strip()]


def kind_of(root, path, git=run_git):
    """MAIN for the repository's main checkout, LOCKED for a locked
    worktree, None for any other; a failed listing is returned as its
    reason, so nothing is removed on a guess."""
    r = git(["worktree", "list", "--porcelain"], root)
    if r.returncode:
        return _failed("worktree list", r)
    for i, lines in enumerate(_entries(r.stdout or "")):
        head = lines[0] if lines else ""
        if not same_path(head[len("worktree "):], path):
            continue
        if i == 0:
            return MAIN
        if any(x == "locked" or x.startswith("locked ") for x in lines):
            return wt_orphan.ORPHAN if wt_orphan.missing(path) else LOCKED
        return None
    return None


def _failed(what, r):
    err = (r.stderr or "").strip()
    return TIMED_OUT if err.startswith(TIMED_OUT) \
        else f"git {what} failed: {err[:200]}"


def why_kept(path, branch, in_use, git=run_git):
    """None when the holder can go; else why it must stay."""
    if in_use(path):
        return IN_USE
    st = git(["status", "--porcelain"], path)
    if st.returncode:
        return _failed("status", st)
    if st.stdout.strip():
        return "it has uncommitted changes"
    git(["fetch", "-q", "origin",
         f"+refs/heads/{branch}:refs/remotes/origin/{branch}"], path)
    on = git(["branch", "-r", "--contains", "HEAD"], path)
    if on.returncode and (on.stderr or "").startswith(TIMED_OUT):
        return TIMED_OUT
    if on.returncode or not on.stdout.strip():
        return "its HEAD is not on origin (unpushed commits)"
    return None


def remove(root, path, git=run_git):
    """(ok, stderr). Never --force: only a clean tree goes."""
    r = git(["worktree", "remove", path], root)
    return r.returncode == 0, (r.stderr or "").strip()


def block_note(e, why):
    """What the block says: which case it is, and only a safe action."""
    head = f"branch {e.branch} is held by the worktree at {e.path}: "
    if why == MAIN:
        return (head + "it is the main checkout (the owner's), which is "
                "never removed. Switch that checkout to another branch "
                "(e.g. main) when its owner is done; the launch then "
                "succeeds.")
    if why.startswith("git "):
        return (head + f"{why}. Check that worktree by hand; the launch "
                "succeeds once it no longer holds the branch.")
    return (head + f"{why}. Save or push its work, then `git worktree "
            f"remove {e.path}`; the launch then succeeds.")


def _why(o, e, git):
    if busy(o.store, e.path):
        return IN_USE
    kind = kind_of(o.root, e.path, git)
    if kind is not None:
        return kind
    return why_kept(e.path, e.branch, lambda p: False, git)


def on_held(o, t, e, now, git=run_git):
    """The launch of t failed on BranchHeld e. Returns what was done:
    'freed', 'waiting' or 'blocked'."""
    why = _why(o, e, git)
    if why == wt_orphan.ORPHAN:
        ok, err = wt_orphan.release(o.root, e.path, git)
        if ok:
            o.store.event(t["id"], "worktree_freed",
                          f"{e.path} held {e.branch}: {why}; unlocked and "
                          "pruned, relaunching")
            o.store.set_task(t["id"], not_before=now)
            return "freed"
        why = f"git worktree unlock/prune failed: {err[:200]}"
    if why is None:
        ok, err = remove(o.root, e.path, git)
        if ok:
            o.store.event(t["id"], "worktree_freed",
                          f"{e.path} held {e.branch}: clean, pushed, no run; "
                          "removed, relaunching")
            o.store.set_task(t["id"], not_before=now)
            return "freed"
        why = f"git worktree remove failed: {err[:200]}"
    o.store.event(t["id"], "launch_failed", f"{e} ({why})")
    if why in _WAIT:
        o.store.set_task(t["id"], not_before=now + BUSY_RETRY_S)
        return "waiting"
    cause = "infra" if why == MAIN or why.startswith("git ") else "conflict"
    o._block(t, block_note(e, why), cause=cause)
    return "blocked"
