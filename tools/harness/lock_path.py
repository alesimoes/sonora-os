"""One spelling for a path a lock entry and a run both name.

build-slot.sh records `cwd=$PWD`, the real path; state.json records the
worktree as the daemon was given it, which on this host goes through a
symlink (/home/.../sound -> /mnt/dados/source/sound). Compared as text they
never matched: lock_owner_ended was dead code and a run holding the lock
was not seen as building (2026-11-18). Posix paths are resolved on a posix
host; Windows forms (C:\\x, C:/x, /c/x) compare equal and case-folded.
"""
import os
import re

_DRIVE_MSYS = re.compile(r"^/([a-zA-Z])/(.*)$")
_DRIVE = re.compile(r"^[a-zA-Z]:/")


def norm(path, realpath=os.path.realpath, posix_host=(os.name != "nt")):
    p = (path or "").replace("\\", "/")
    m = _DRIVE_MSYS.match(p)
    if m:
        p = f"{m.group(1)}:/{m.group(2)}"
    elif posix_host and p.startswith("/"):
        p = realpath(p)
    p = p.rstrip("/")
    return p.lower() if _DRIVE.match(p) else p
