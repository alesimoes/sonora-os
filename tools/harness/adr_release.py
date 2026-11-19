"""A plan that needs no ADR gives back the one the daemon reserved (2026-11-18).

The daemon reserves an ADR number when it opens a feature. An architect
whose plan turned out empty or hardware-only wrote `adr: null` (or a
placeholder) and either kept `reserved.adr` or left it out; validate_plan
then refused the plan ("reserved.adr is set but adr (the file) is null",
"adr path must contain ADR-NNNN") and every relaunch burned a run on the
same refusal (drivers.sync.ltc.rest-175, system.usb.windows-176). A plan
that names no ADR file is a plan that needs none: the reservation is
released and the plan validated without it. A plan that names a real ADR
file still has to carry the reserved number.
"""
import re

_FILE = re.compile(r"ADR-\d{4}|\.md\s*$", re.I)


def names_no_adr(plan):
    """True when the plan's `adr` is empty or a placeholder, not a file."""
    adr = plan.get("adr") if isinstance(plan, dict) else None
    if adr is None:
        return True
    return isinstance(adr, str) and not _FILE.search(adr.strip())


def apply(store, owner, plan):
    """Release owner's ADR reservation when the plan names no ADR file and
    clear the plan's copy of it. Returns the number released, or None."""
    if not isinstance(plan, dict) or not names_no_adr(plan):
        return None
    if isinstance(plan.get("reserved"), dict):
        plan["reserved"]["adr"] = None
    if "adr" in plan:
        plan["adr"] = None
    return store.release("adr", owner)
