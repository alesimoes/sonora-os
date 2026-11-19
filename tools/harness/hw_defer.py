"""Hardware or human checks never block (owner amendment, 2026-11-18).

Tasks whose remaining part needed real hardware or a human listening test
sat `blocked` (cause `hardware`) waiting for the owner. Their features never
closed, and the lead was woken on every cooldown to fill a floor it could
not fill. The rule now: the software side is finished against a simulation
(fake device, recorded or synthetic fixtures, loopback, injected clock) and
merges; the real check becomes one line of the deferred final-acceptance
list, run at the end of the project. Nothing here is ever `blocked`.

  * the note says a simulation test already covers it -> the task closes;
  * a work task without one -> back to `building`, told to write it;
  * a wake (plan) task without one -> closed, and a work task that writes
    the simulation is queued in its feature.
"""
import re

from . import blockinfo, owner_route

LIST_FILE = "final-acceptance.md"
SIM_AGENT = "tester"
_SIM = re.compile(r"\b(?:simulat\w*|fake\s+\w+|loopback|synthetic|"
                  r"recorded\s+fixtures?|injected\s+clock)\b", re.I)
_OK = re.compile(r"\b(?:pass(?:es|ed|ing)?|green|covered|exists?|in place)\b",
                 re.I)
WRITE_SIM = ("Only a hardware/human check was left. Finish the software side "
             "against a simulation (fake device, recorded or synthetic "
             "fixtures, loopback, injected clock) with a test that stands in "
             "for the real check; the real check is deferred to final "
             "acceptance and is not your task.")


def is_hardware(t):
    """The block is a hardware or human-test run, by cause or by note."""
    return t.get("cause") == owner_route.HARDWARE \
        or blockinfo.cause_of(t) == owner_route.HARDWARE


def has_simulation(note):
    """The note says a simulated test already stands in for the check."""
    text = note or ""
    return bool(_SIM.search(text)) and bool(_OK.search(text))


def entry(t, why):
    """One final-acceptance line: the task, the real check, the stand-in."""
    first = " ".join((why or "").split())[:400]
    return (f"- [ ] {t['id']} (feature {t.get('feature_id') or t['id']}): "
            f"{first}\n")


def record(o, t, why):
    """Append the deferred real check to the final-acceptance list."""
    with open(o._p(LIST_FILE), "a", encoding="utf-8") as f:
        f.write(entry(t, why))
    o.store.event(t["id"], "final_acceptance", (why or "")[:200])


def _sim_task_id(t):
    return f"{t.get('feature_id') or t['id']}.simulation"


def _sim_agent(o, t):
    sib = [s for s in o.store.tasks() if s["kind"] == "work"
           and s["feature_id"] == t.get("feature_id")]
    return sib[0]["agent"] if sib else SIM_AGENT


def _sim_track(o, t):
    """Wakes carry no track; the feature they serve does."""
    if t.get("track"):
        return t["track"]
    f = o.store.get_feature(t.get("feature_id")) if t.get("feature_id") \
        else None
    return (f or {}).get("track")


def _queue_sim(o, t, why):
    tid = _sim_task_id(t)
    if o.store.get_task(tid) is not None:
        return tid
    o.store.add_task(tid, _sim_track(o, t), _sim_agent(o, t),
                     feature_id=t.get("feature_id"),
                     brief=f"{WRITE_SIM}\n\nWhat was left: {why}")
    o.store.event(tid, "simulation_queued", t["id"])
    return tid


def defer(o, t, why, now=None):
    """Settle a hardware-only task without blocking it. Returns the new
    state of t: closed | building."""
    del now  # kept for the caller's signature; nothing here waits
    o._release(t)
    record(o, t, why)
    done = "done against a simulation; real check deferred to final acceptance"
    if has_simulation(why):
        _close(o, t, f"{done}\n{why}")
        return "closed"
    if t["kind"] == "work":
        if t["state"] != "blocked":
            o.store.advance(t["id"], "blocked", note=why)
        o.store.advance(t["id"], "building", note=f"{WRITE_SIM}\n{why}")
        return "building"
    _close(o, t, f"plan left only a hardware/human check; simulation task "
                 f"{_queue_sim(o, t, why)} queued\n{why}")
    return "closed"


def _close(o, t, note):
    o.store.advance(t["id"], "closed", note=note)
    o.store.event(t["id"], "hardware_deferred", note[:200])
