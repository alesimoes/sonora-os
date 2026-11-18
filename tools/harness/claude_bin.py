"""The claude CLI the launcher runs.

A systemd --user service starts with the manager's PATH, which has no
~/.local/bin, where the native installer puts `claude` (Ubuntu host,
2026-11-16): every launch would fail with "No such file". SONORA_CLAUDE
names it outright; otherwise PATH, then the installer's known places.
"""
import os
import shutil

KNOWN = (("~", ".local", "bin", "claude"),
         ("~", ".claude", "local", "claude"))


def resolve(env=None, which=shutil.which, exists=os.path.isfile):
    env = os.environ if env is None else env
    if env.get("SONORA_CLAUDE"):
        return env["SONORA_CLAUDE"]
    if which("claude"):
        return "claude"
    for parts in KNOWN:
        cand = os.path.expanduser(os.path.join(*parts))
        if exists(cand):
            return cand
    return "claude"
