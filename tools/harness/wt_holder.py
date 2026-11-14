"""A branch held by a stale worktree no longer blocks its feature forever.

2026-11-14: PR #769 (feat/time.varispeed) sat CONFLICTING for about 8 h.
Every integrator launch failed with "git worktree add: 'feat/time.varispeed'
is already used by worktree at C:/source/sound/.claude/worktrees/tv-int" (a
checkout left by a hand integration), the daemon spent its three relaunches,
escalated, and the supervisor re-sent "no integrator for Nh" every hour.

On that error the holder is looked at. Clean, its HEAD on origin and no live
run in it: nothing can be lost, so it is removed (`git worktree remove`,
never --force) and the task relaunches on the next tick without spending an
attempt. A live run in it: the task waits for that run. Anything else
(uncommitted or unpushed work, a failed removal): the task is blocked with
the exact path and the reason, so a fixer or the stall resolver can act.
"""
import os
import re
import subprocess

_HELD = re.compile(r"'(?P<branch>[^']+)' is already (?:used by worktree|"
                   r"checked out) at '?(?P<path>[^'\r\n]+?)'?\s*$", re.M)
BUSY_RETRY_S = 300
IN_USE = "a live run works in it"


class BranchHeld(RuntimeError):
    """`git worktree add` refused: another worktree has the branch."""

    def __init__(self, branch, path, stderr):
        super().__init__("git worktree add: " + stderr)
        self.branch, self.path = branch, path


def holder_of(stderr):
    """(branch, path) git names as the branch's holder, else None."""
    m = _HELD.search(stderr or "")
    return (m.group("branch"), m.group("path").strip()) if m else None


def run_git(args, cwd):
    return subprocess.run(["git", "-C", cwd, *args], capture_output=True,
                          text=True)


def same_path(a, b):
    def norm(p):
        return os.path.normcase(os.path.realpath(p.replace("\\", "/")))
    return bool(a and b) and norm(a) == norm(b)


def busy(store, path):
    return any(same_path(r.get("worktree"), path)
               for r in store.active_runs())


def why_kept(path, branch, in_use, git=run_git):
    """None when the holder can go; else why it must stay."""
    if in_use(path):
        return IN_USE
    st = git(["status", "--porcelain"], path)
    if st.returncode:
        return f"git status failed: {st.stderr.strip()[:200]}"
    if st.stdout.strip():
        return "it has uncommitted changes"
    git(["fetch", "-q", "origin",
         f"+refs/heads/{branch}:refs/remotes/origin/{branch}"], path)
    on = git(["branch", "-r", "--contains", "HEAD"], path)
    if on.returncode or not on.stdout.strip():
        return "its HEAD is not on origin (unpushed commits)"
    return None


def remove(root, path, git=run_git):
    """(ok, stderr). Never --force: only a clean tree goes."""
    r = git(["worktree", "remove", path], root)
    return r.returncode == 0, (r.stderr or "").strip()


def on_held(o, t, e, now, git=run_git):
    """The launch of t failed on BranchHeld e. Returns what was done:
    'freed', 'waiting' or 'blocked'."""
    why = why_kept(e.path, e.branch, lambda p: busy(o.store, p), git)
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
    if why == IN_USE:
        o.store.set_task(t["id"], not_before=now + BUSY_RETRY_S)
        return "waiting"
    cause = "infra" if why.startswith("git ") else "conflict"
    o._block(t, f"branch {e.branch} is held by the worktree at {e.path}: "
                f"{why}. Save or push its work, then `git worktree remove "
                f"{e.path}`; the launch then succeeds.", cause=cause)
    return "blocked"
