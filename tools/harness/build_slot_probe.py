"""Whether a run's worktree holds or waits on the machine-wide build lock
(tools/build-slot.sh --list). Split out of scheduler.py (2026-11-14) so the
staffing policy stays one concern; scheduler re-exports both public names."""
import os
import re
import subprocess

from harness import shell


def holds_build_slot(root, worktree):
    """True when tools/build-slot.sh --list shows a holder or a waiter whose
    cwd is this worktree (the machine-wide lock lives under
    %LOCALAPPDATA%/sonora). A waiter counts: its build is the agent's work,
    and a run killed as stalled while its build sat in the queue never
    finished (2026-11-07)."""
    if not worktree:
        return False
    script = os.path.join(root, "tools", "build-slot.sh")
    try:
        out = subprocess.run([shell.bash(), script, "--list"], capture_output=True,
                             text=True, timeout=15).stdout
    except (OSError, subprocess.SubprocessError):
        return False
    return holder_in_list(out, worktree)


def _posix(path):
    """Both C:/x/y and /c/x/y (the shell's $PWD) become c:/x/y."""
    p = path.replace("\\", "/")
    m = re.match(r"^/([a-zA-Z])/(.*)$", p)
    p = f"{m.group(1)}:/{m.group(2)}" if m else p
    return p.lower() if re.match(r"^[a-zA-Z]:/", p) else p


# Task worktrees live under the daemon checkout; their builds are theirs,
# not the wake runs' that work in the checkout itself.
NESTED = "/.claude/worktrees/"


def holder_in_list(listing, worktree):
    want = _posix(worktree if re.match(r"^([a-zA-Z]:)?[\\/]", worktree)
                  else os.path.abspath(worktree))
    for line in listing.splitlines():
        if not line.startswith(("holds ", "waits ")):
            continue
        m = re.search(r"cwd=(.*?)\s+cmd=", line)
        cwd = m.group(1) if m else ""
        cwd = _posix(cwd)
        if cwd and (cwd == want or (cwd.startswith(want + "/") and
                                    not cwd.startswith(want + NESTED))):
            return True
    return False
