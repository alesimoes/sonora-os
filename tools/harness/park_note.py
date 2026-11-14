"""Does a parked remainder's note name software still to build? (2026-11-14)

A remainder plan wake blocked as a hardware run says what is left in its
summary (remainder.plan_lines asks for "a summary that lists each open
part"). Only the parts after an open-parts marker count ("Still open:",
"Open parts:", "Left:", "Remaining:"), split at top-level commas and
semicolons; a part that does not name hardware (owner_route's rule) is
software. A note with no such list names no software: the owner's rule of
2026-11-13 keeps hardware validations parked until the product is complete,
so a guess must never re-plan them.
"""
import re

from . import owner_route

_MARK = re.compile(r"\b(?:still\s+open|open\s+parts?|left|remaining|"
                   r"not\s+(?:yet\s+)?done)\s*:", re.I)
_NOTHING = re.compile(r"^(?:none|nothing(?:\s+else)?|n/?a)\W*$", re.I)


def _split(text):
    """Top-level parts of a list: commas inside parentheses stay."""
    parts, depth, cur = [], 0, []
    for ch in text:
        depth += (ch in "([{") - (ch in ")]}")
        if depth <= 0 and ch in ",;\n":
            parts.append("".join(cur))
            cur, depth = [], 0
        else:
            cur.append(ch)
    parts.append("".join(cur))
    return [p.strip(" -*\t.") for p in parts]


def open_parts(note):
    """Every part listed after an open-parts marker in note."""
    out = []
    for m in _MARK.finditer(note or ""):
        rest = note[m.end():]
        end = re.search(r"\.\s+[A-Z]|\n\s*\n", rest)
        out += _split(rest[:end.start() if end else len(rest)])
    return [p for p in out if p and not _NOTHING.match(p)]


def software_parts(note):
    """The listed open parts that do not name a hardware run."""
    return [p for p in open_parts(note)
            if owner_route.cause(p) != owner_route.HARDWARE]
