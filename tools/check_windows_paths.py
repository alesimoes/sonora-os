#!/usr/bin/env python3
"""Paths a Windows checkout cannot create, read one per line from stdin.

`docs/protocol/ssp/v1/aux.add.schema.json` made every Windows job of the
nightly fail at checkout ("invalid path", run 48076319013): Windows refuses a
path component whose name before the first dot is a device name (AUX, CON,
NUL, PRN, COM1-9, LPT1-9, any case), ends in a dot or a space, or holds one of
<>:"|?*. Prints each bad path with the reason; exit 1 when there is one.
"""
import re
import sys

_DEVICE = re.compile(r"^(aux|con|nul|prn|com[1-9]|lpt[1-9])$", re.I)
_ILLEGAL = set('<>:"|?*')


def component_problem(name):
    """Why Windows refuses this one path component, or None."""
    if _DEVICE.match(name.split(".", 1)[0]):
        return "a Windows device name"
    if name.endswith((".", " ")):
        return "ends in a dot or a space"
    if any(c in _ILLEGAL or ord(c) < 32 for c in name):
        return 'holds one of <>:"|?* or a control character'
    return None


def path_problem(path):
    for part in path.split("/"):
        why = component_problem(part)
        if why:
            return f"{part!r} is {why}" if why.startswith("a ") else f"{part!r} {why}"
    return None


def main(lines):
    bad = 0
    for line in lines:
        path = line.rstrip("\n")
        why = path_problem(path) if path else None
        if why:
            print(f"{path}: {why}; a Windows checkout cannot create it")
            bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.stdin))
