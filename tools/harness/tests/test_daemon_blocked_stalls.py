"""The daemon stops stalling on blocked tasks (owner order 2026-11-18,
plan planning/plans/daemon-blocked-stalls.md): the sweep names what it
touched, a feature held by a wake shows why, a wake-only feature closes,
hardware-only work is simulated and deferred (never blocked), and a plan
that needs no ADR releases the reserved one."""
import os
import unittest

import support
from harness import (adr_release, feature_sync, hw_defer, scheduler, status,
                     triage_sweep)

HW = "accept passes in software; only the UMC1820 hardware run is left"


class Stalls(support.DaemonCase):
    def setUp(self):
        super().setUp()
        self.o = self.make(dry_run=True, floors={"daw": 0})
        self.lines = []
        self.o.log = self.lines.append

    def work(self, tid, state="building", fid=None):
        self.o.store.add_task(tid, "daw", "rt-engineer", state=state,
                              files=[f"{tid}/**"], feature_id=fid)

    def wake(self, tid, fid, state="blocked", note="", **kw):
        self.o.store.add_task(tid, "daw", "architect", kind="wake",
                              state=state, feature_id=fid)
        self.o.store.set_task(tid, note=note, **kw)

    def block(self, tid, note, **kw):
        self.o.store.advance(tid, "blocked", note=note)
        if kw:
            self.o.store.set_task(tid, **kw)

    def state(self, tid):
        return self.o.store.get_task(tid)["state"]

    def acceptance(self):
        p = self.o._p(hw_defer.LIST_FILE)
        return open(p, encoding="utf-8").read() if os.path.exists(p) else ""

    # 1. the sweep log names the tasks
    def test_sweep_log_names_task_ids(self):
        self.work("a")
        self.block("a", "broker unreachable: WinError 10061")
        triage_sweep.sweep(self.o, 100.0)
        self.assertTrue(any("a" in l.split(":", 1)[-1] and "1 blocked" in l
                            for l in self.lines), self.lines)
        self.assertEqual(triage_sweep.sweep_line(["x", "y"]),
                         "triage sweep dealt with 2 blocked task(s): x, y")

    # 2. a feature blocked by a wake task says why
    def test_status_reason_from_blocked_wake(self):
        self.o.store.add_feature("f2", "daw")
        self.o.store.set_feature("f2", state="blocked")
        self.wake("wake-architect-f2", "f2", note="plan refused twice")
        d = status.build(self.o.store, scheduler.Config(), 0.0, [], {},
                         "live", False, False, 0, (), 0)
        f = next(x for x in d["features"] if x["id"] == "f2")
        self.assertEqual(f["blocked_reason"], "plan refused twice")
        self.assertEqual([h["task"] for h in f["held_by"]],
                         ["wake-architect-f2"])

    # 3. a feature whose only task is a closed wake closes
    def test_wake_only_feature_closes(self):
        self.o.store.add_feature("f3", "daw")
        self.o.store.set_feature("f3", state="blocked")
        self.wake("wake-architect-f3", "f3", state="closed")
        self.clock.offset += 200
        feature_sync.sync(self.o, self.o.clock())
        self.assertEqual(self.o.store.get_feature("f3")["state"], "closed")

    # 4. hardware-only: simulate, defer, never blocked
    def test_hardware_work_block_goes_back_to_write_simulation(self):
        self.work("h1")
        self.block("h1", HW, cause="hardware")
        triage_sweep.sweep(self.o, 100.0)
        t = self.o.store.get_task("h1")
        self.assertEqual(t["state"], "building")
        self.assertIn("simulation", t["note"])
        self.assertIn("h1", self.acceptance())

    def test_hardware_with_simulation_closes_and_feature_closes(self):
        self.work("h2")
        self.o.store.set_feature("h2", state="building")
        self.block("h2", "simulated loopback test passes; UMC1820 hardware "
                         "run left", cause="hardware")
        triage_sweep.sweep(self.o, 100.0)
        self.assertEqual(self.state("h2"), "closed")
        self.clock.offset += 200
        feature_sync.sync(self.o, self.o.clock())
        self.assertEqual(self.o.store.get_feature("h2")["state"], "closed")
        self.assertIn("h2", self.acceptance())

    def test_hardware_only_plan_wake_queues_simulation_task(self):
        self.o.store.add_feature("f4", "daw")
        self.wake("wake-architect-f4", "f4", note=HW, cause="hardware")
        triage_sweep.sweep(self.o, 100.0)
        self.assertEqual(self.state("wake-architect-f4"), "closed")
        sim = self.o.store.get_task("f4.simulation")
        self.assertEqual((sim["state"], sim["kind"]), ("queued", "work"))
        self.assertIn("wake-architect-f4", self.acceptance())

    def test_agent_hardware_block_is_never_blocked(self):
        self.work("h3")
        t = self.o.store.get_task("h3")
        self.o._on_agent_blocked(t, "engineer", {"summary": HW,
                                 "needs_owner": "run on the UMC1820 hardware"},
                                 100.0)
        self.assertEqual(self.state("h3"), "building")
        self.assertEqual(self.o.store.tasks(states=("blocked",)), [])

    # 5. a plan that names no ADR releases the reserved one
    def test_plan_without_adr_releases_reservation(self):
        s = self.o.store
        n = s.reserve("adr", "feature:f5", 100)
        plan = {"adr": None, "reserved": {"adr": n, "protocol": None,
                                          "formats": []}}
        self.assertEqual(adr_release.apply(s, "feature:f5", plan), n)
        self.assertIsNone(plan["reserved"]["adr"])
        self.assertEqual([r for r in s.reservations() if r["kind"] == "adr"],
                         [])

    def test_plan_naming_an_adr_keeps_reservation(self):
        s = self.o.store
        n = s.reserve("adr", "feature:f6", 100)
        plan = {"adr": f"brain/decisions/ADR-{n:04d}-x.md",
                "reserved": {"adr": n}}
        self.assertIsNone(adr_release.apply(s, "feature:f6", plan))
        self.assertEqual(plan["reserved"]["adr"], n)
        self.assertTrue(adr_release.names_no_adr({"adr": "N/A"}))


if __name__ == "__main__":
    unittest.main()
