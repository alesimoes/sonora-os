"""Partial work keeps a remainder (2026-11-14): a closed partial root is
continued (drivers.sync.ltc was closed with partial=1 and nothing tracked
its rest), and hardware parking keys only on the remainder's plan wake,
says what is left and is re-checked (ui.mixer.io.rest-46 was parked forever
although its own note listed UI work still open)."""
import json
import unittest

import support
from harness import pool_prompt, remainder, remainder_park

ROOT = "ui.mixer.io"
REST = ROOT + ".rest"
LEFT = ("Still open: aux/Master inserts (PluginHosting keyed by strip), "
        "hardware output check on the UMC1820")


class Case(support.DaemonCase):
    def make(self, **kw):
        kw.setdefault("floors", {"daw": 0})
        return super().make(**kw)

    def feature(self, o, fid=ROOT, state="merged", pr=753, partial=True,
                ids=None, track="daw"):
        s = o.store
        s.add_feature(fid, track, branch=f"feat/{fid}", partial=partial)
        s.set_meta(f"feature:{fid}", json.dumps(
            {"backlog_ids": ids or [fid], "track": track}))
        s.set_feature(fid, state=state, pr=pr)

    def propose(self, o, fid=ROOT, ids=None):
        return o.flow.on_proposal({"feature": fid, "track": "daw",
                                   "backlog_ids": ids or [fid]}, "lead")

    def lead_prompt(self, o):
        wid = "wake-lead-pool_under_floor-daw-7"
        o.store.add_task(wid, None, "lead", kind="wake")
        o.store.set_task(wid, event="pool_under_floor")
        return pool_prompt.text(o.store, wid)

    def park(self, o, fid=REST, event="plan_request", note=LEFT):
        wid = f"wake-architect-{event}-{fid}-46"
        o.store.add_task(wid, None, "architect", kind="wake", feature_id=fid)
        o.store.set_task(wid, event=event)
        # A park made before 2026-11-18: since then the daemon defers a
        # hardware block instead (hw_defer), so the legacy state is built
        # directly; flow.tick (no triage sweep) still has to handle it.
        o.store.set_task(wid, state="blocked", cause="hardware",
                         note=f"{note}\nParked hardware run: Run the output "
                              "check on the UMC1820 hardware unit.")
        o.flow.on_wake_blocked(o.store.get_task(wid))
        return wid


class ClosedPartialRoot(Case):
    def test_closed_partial_root_is_offered_and_opens_its_rest(self):
        o = self.make()
        self.feature(o, "drivers.sync.ltc", state="closed", pr=None)
        rows = remainder.continuable(o.store)
        self.assertEqual([r["next"] for r in rows], ["drivers.sync.ltc.rest"])
        self.assertIn("- drivers.sync.ltc (daw, closed partial, no PR): "
                      "propose feature drivers.sync.ltc.rest",
                      self.lead_prompt(o))
        self.assertTrue(self.propose(o, "drivers.sync.ltc"))
        self.assertEqual(o.store.get_feature("drivers.sync.ltc.rest")["state"],
                         "queued")

    def test_closed_whole_root_is_not_offered(self):
        o = self.make()
        self.feature(o, "drivers.sync.ltc", state="closed", partial=False)
        self.assertEqual(remainder.continuable(o.store), [])


class Parking(Case):
    def opened(self):
        o = self.make()
        self.feature(o)
        self.assertTrue(self.propose(o))
        return o

    def test_only_the_remainder_plan_wake_parks(self):
        o = self.make()
        self.feature(o)
        self.park(o, fid=ROOT, event="task_done")   # not a remainder plan
        self.assertEqual(remainder.parked(o.store), [])
        self.assertEqual([r["next"] for r in remainder.continuable(o.store)],
                         [REST])

    def test_parked_remainder_says_what_is_left(self):
        o = self.opened()
        self.park(o)
        self.assertEqual(remainder.parked(o.store), [ROOT])
        text = self.lead_prompt(o)
        self.assertIn(f"- {ROOT}: Still open: aux/Master inserts", text)
        self.assertIn("a later merge on the same item re-plans them", text)
        self.assertFalse(self.propose(o))

    def test_a_later_merge_on_the_item_replans_the_remainder(self):
        o = self.opened()
        wid = self.park(o)
        self.assertEqual(o.store.get_feature(REST)["state"], "blocked")
        o.flow.tick(o.clock())
        self.assertEqual(o.store.get_task(wid)["state"], "blocked")
        self.clock.offset += 60
        self.feature(o, "ui.mixer.io_inserts", pr=790, partial=False,
                     ids=[ROOT])
        o.flow.tick(o.clock())
        self.assertEqual(o.store.get_task(wid)["state"], "closed")
        self.assertIn("merge of ui.mixer.io_inserts",
                      o.store.get_task(wid)["note"])
        self.assertEqual(o.store.get_feature(REST)["state"], "planning")
        queued = [w["id"] for w in o.store.tasks(kind="wake")
                  if w["state"] == "queued" and w["feature_id"] == REST]
        self.assertEqual(len(queued), 1)
        self.assertEqual(remainder.parked(o.store), [])

    def test_parking_expires(self):
        o = self.opened()
        wid = self.park(o)
        self.clock.offset += remainder_park.PARK_TTL_S + 1
        o.flow.tick(o.clock())
        self.assertEqual(o.store.get_task(wid)["state"], "closed")
        self.assertEqual(o.store.get_feature(REST)["state"], "planning")

    def test_a_hardware_only_parking_does_not_expire(self):
        """Owner 2026-11-13: hardware validations wait for the product; no
        re-plan every 72 h, only a later merge un-parks it."""
        o = self.opened()
        wid = self.park(o, note="Only the UMC1820 hardware output check is "
                                "left; all code is on main (PR #753).")
        for _ in range(3):
            self.clock.offset += remainder_park.PARK_TTL_S + 1
            o.flow.tick(o.clock())
        self.assertEqual(o.store.get_task(wid)["state"], "blocked")
        self.assertEqual(o.store.get_feature(REST)["state"], "blocked")
        self.feature(o, "ui.mixer.io_inserts", pr=790, partial=False,
                     ids=[ROOT])
        o.flow.tick(o.clock())
        self.assertEqual(o.store.get_task(wid)["state"], "closed")

    def test_a_reopen_of_an_old_merge_is_not_a_merge(self):
        """catalogue.reopen's set_feature(partial=1) stamps `updated`; the
        merge time is merged_at."""
        o = self.opened()
        self.feature(o, "ui.mixer.io_old", pr=700, partial=False, ids=[ROOT])
        self.clock.offset += 60
        wid = self.park(o)
        self.clock.offset += 60
        o.store.set_feature("ui.mixer.io_old", partial=1)
        o.flow.tick(o.clock())
        self.assertEqual(o.store.get_task(wid)["state"], "blocked")

    def test_the_brief_asks_for_every_software_part(self):
        o = self.opened()
        text = "\n".join(remainder.plan_lines(o.flow, REST))
        self.assertIn("Plan every part that can be built and tested without "
                      "hardware", text)


if __name__ == "__main__":
    unittest.main()
