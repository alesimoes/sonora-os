"""Stopping a detached process and everything it started (an agent run, a
docker client): the dashboard's run.stop and the supervisor use it. Best
effort: the process may already be gone."""
import os
import signal
import subprocess
import sys


def protected(pid):
    """True for a pid that must never be signalled: none, init, this
    process, or one of this process's threads. On Linux a thread id is a
    pid to kill(2) and getpgid(2): signalling it kills the whole process,
    so a stale pid the kernel reused for a thread of ours would end the
    caller (2026-11-17, #946)."""
    if not pid or int(pid) <= 1 or int(pid) == os.getpid():
        return True
    return sys.platform.startswith("linux") and \
        os.path.exists(f"/proc/self/task/{int(pid)}")


def kill_tree(pid):
    if protected(pid):
        return   # see launcher.kill_tree
    try:
        if sys.platform == "win32":
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(pid)],
                           capture_output=True, timeout=30)
        else:
            pg = os.getpgid(pid)
            if pg <= 1 or pg == os.getpgrp():
                os.kill(pid, signal.SIGTERM)
            else:
                os.killpg(pg, signal.SIGTERM)
    except (OSError, subprocess.SubprocessError):
        pass
