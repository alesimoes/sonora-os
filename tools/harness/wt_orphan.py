"""A locked worktree whose checkout does not exist on this host is dead.

2026-11-18: 25 `launch_failed` events in the daemon's events.jsonl, all
"'feat/<item>' is already used by worktree at '.../.git/worktrees/agent-X/
C:/source/sound/.claude/worktrees/agent-X' (it is a locked worktree (a live
agent's))". Those registrations were made by Claude Code agents when the
repository ran on Windows (gitdir `C:/source/sound/...`, lock reason
"claude agent agent-X (pid N)" of a Windows pid). On Linux the path does not
exist, so no agent can be running in it and no uncommitted work can be
there; but the lock keeps `git worktree prune` from dropping it, and
wt_holder treated LOCKED as "a live agent, wait 300 s" forever: the task
retried every 5 minutes, logging launch_failed each time.

Such a holder is released the git way: `git worktree unlock` then
`git worktree prune`, which only drops registrations whose checkout is gone
(branch refs and commits stay). A locked worktree whose directory exists is
never touched.
"""
import os

ORPHAN = "a locked worktree whose checkout is missing on this host"


def missing(path):
    """True when git names a checkout that is not on this disk."""
    return bool(path) and not os.path.exists(path.replace("\\", "/"))


def release(root, path, git):
    """(ok, stderr): unlock the dead registration and prune it."""
    r = git(["worktree", "unlock", path], root)
    if r.returncode:
        return False, (r.stderr or "").strip()
    r = git(["worktree", "prune"], root)
    return r.returncode == 0, (r.stderr or "").strip()
