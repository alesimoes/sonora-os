"""'Done' in the daemon is checked against planning/progress.json on main
(2026-11-14: interchange.audio.export merged as #740 with partial=0 while
its item still named an open part, and a re-plan then closed it as
'closure recorded')."""
import json
import os
import unittest

import support
from harness import catalogue, closures, remainder, replan

FID = "interchange.audio.export"
EVIDENCE = ("PR #740: lossy Opus/Vorbis codec seam (ADR-0182) on main; "
            "Bounce-window exposure of lossy formats unverified")


def progress(*items):
    return json.dumps({"fronts": [{"id": "f", "modules": [
        {"id": "m", "items": list(items)}]}]})


def item(iid=FID, status="doing", evidence=EVIDENCE):
    return {"id": iid, "title": "t", "status": status, "evidence": evidence}


class Case(support.DaemonCase):
    def make(self, **kw):
        kw.setdefault("floors", {"daw": 0})
        o = super().make(**kw)
        o.flow.ingest_plan = lambda fid: (True, [])
        return o

    def on_main(self, *items):
        self.forge.main[catalogue.PATH] = progress(*items)

    def feature(self, o, fid=FID, state="merged", pr=740, partial=False):
        o.store.add_feature(fid, "daw", branch=f"feat/{fid}", partial=partial)
        o.store.set_meta(f"feature:{fid}", json.dumps(
            {"backlog_ids": [remainder.root_of(fid)], "track": "daw"}))
        o.store.set_feature(fid, state=state, pr=pr)

    def tick(self, o, step=catalogue.SWEEP_S + 1):
        self.clock.offset += step
        o.flow.tick(o.clock())


class Sweep(Case):
    def test_whole_merge_with_the_item_open_gets_a_remainder(self):
        o = self.make()
        self.on_main(item())
        self.feature(o)
        self.tick(o)
        self.assertTrue(o.store.get_feature(FID)["partial"])
        self.assertEqual([r["next"] for r in remainder.continuable(o.store)],
                         [FID + ".rest"])
        self.assertTrue(o.flow.on_proposal(
            {"feature": FID, "track": "daw", "backlog_ids": [FID]}, "lead"))
        brief = "\n".join(remainder.plan_lines(o.flow, FID + ".rest"))
        self.assertIn("Bounce-window exposure of lossy formats", brief)

    def test_a_merge_waits_for_the_catalogue_to_see_it(self):
        o = self.make()
        self.on_main(item(evidence="PR #600: the codec seam"))
        self.feature(o)
        self.tick(o)
        self.assertFalse(o.store.get_feature(FID)["partial"])
        self.tick(o, catalogue.GRACE_S)
        self.assertTrue(o.store.get_feature(FID)["partial"])

    def test_a_done_item_settles_once(self):
        o = self.make()
        self.on_main(item(status="done"))
        self.feature(o)
        self.tick(o)
        self.assertFalse(o.store.get_feature(FID)["partial"])
        self.assertEqual(o.store.get_meta(f"catalogue:{FID}"), "settled")
        self.on_main(item())        # judged once: no later flip-flop
        self.tick(o)
        self.assertFalse(o.store.get_feature(FID)["partial"])

    def test_closed_without_merge_is_the_owner_call(self):
        o = self.make()
        self.on_main(item())
        self.feature(o, state="closed", pr=None)
        o.store.add_task(FID + ".a", "daw", "x", feature_id=FID)
        o.store.advance(FID + ".a", "closed", note="closed without merge")
        self.tick(o)
        self.assertFalse(o.store.get_feature(FID)["partial"])

    def test_a_closed_remainder_whose_item_is_open_continues(self):
        o = self.make()
        self.on_main(item())
        self.feature(o, partial=True)
        rest = FID + ".rest"
        self.feature(o, rest, state="closed", pr=None)
        o.store.add_task(rest + ".a", "daw", "x", feature_id=rest)
        o.store.advance(rest + ".a", "closed", note=remainder.EMPTY_WHY)
        o.store.set_feature(FID, partial=0)    # what complete() did
        self.tick(o)
        self.assertTrue(o.store.get_feature(FID)["partial"])
        self.assertEqual([r["next"] for r in remainder.continuable(o.store)],
                         [FID + ".rest2"])

    def stays_whole(self, extra, data):
        """2026-11-14: logic.loop_browser, mixassist.* are optional items
        (progress.is_optional); their merges must stay whole."""
        o = self.make()
        doc = json.loads(progress(dict(item(), **extra)))
        self.forge.main[catalogue.PATH] = json.dumps(dict(doc, **data))
        self.feature(o)
        self.tick(o, catalogue.GRACE_S + 1)
        self.assertFalse(o.store.get_feature(FID)["partial"])
        self.assertEqual(o.store.get_meta(f"catalogue:{FID}"), "settled")

    def test_an_optional_item_never_reopens(self):
        self.stays_whole({"optional": True}, {})

    def test_a_post_launch_item_never_reopens(self):
        self.stays_whole({"phase": "9"}, {"post_launch_phases": ["9"]})

    def test_the_grace_counts_from_the_merge_not_the_last_write(self):
        """store._update stamps `updated` on every write; the grace is read
        from merged_at."""
        o = self.make()
        self.on_main(item(evidence="PR #600: the codec seam"))
        self.feature(o)
        merged = o.store.get_feature(FID)["merged_at"]
        self.clock.offset += catalogue.GRACE_S - 60
        o.store.set_feature(FID, fixes=1)      # any later write
        self.assertEqual(o.store.get_feature(FID)["merged_at"], merged)
        self.tick(o, 120)
        self.assertTrue(o.store.get_feature(FID)["partial"])

    def test_no_catalogue_changes_nothing(self):
        o = self.make()
        self.feature(o)
        self.tick(o)
        self.assertFalse(o.store.get_feature(FID)["partial"])


class EmptyPlan(Case):
    REST = FID + ".rest"

    def opened(self):
        o = self.make()
        self.on_main(item())
        self.feature(o, partial=True)
        self.assertTrue(o.flow.on_proposal(
            {"feature": FID, "track": "daw", "backlog_ids": [FID]}, "lead"))
        return o

    def write(self, o, plan, fid=None):
        path = o.flow.plan_file(fid or self.REST)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            json.dump(plan, f)

    def test_uncited_empty_plan_is_rejected(self):
        o = self.opened()
        self.write(o, {"tasks": []})
        ok, errs = remainder.ingest(o.flow, self.REST)
        self.assertFalse(ok)
        self.assertIn(FID, errs[0])
        self.assertIn("Bounce-window", errs[0])
        self.assertEqual(o.store.get_feature(self.REST)["state"], "queued")

    def test_empty_plan_with_open_parts_is_rejected(self):
        o = self.opened()
        self.write(o, {"tasks": [], "closure": {
            "item": FID, "open_parts": ["Bounce window lossy choices"]}})
        ok, errs = remainder.ingest(o.flow, self.REST)
        self.assertFalse(ok)
        self.assertIn("plan it as tasks", errs[0])

    def test_cited_empty_plan_closes_and_stays_closed(self):
        o = self.opened()
        self.write(o, {"tasks": [], "closure": {"item": FID,
                                               "open_parts": []}})
        self.assertEqual(remainder.ingest(o.flow, self.REST), (True, []))
        self.assertEqual(o.store.get_feature(self.REST)["state"], "closed")
        self.tick(o)
        self.assertFalse(o.store.get_feature(FID)["partial"])

    def test_item_not_in_the_catalogue_needs_no_citation(self):
        o = self.opened()
        self.on_main(item("something.else"))
        self.write(o, {"tasks": []})
        self.assertEqual(remainder.ingest(o.flow, self.REST), (True, []))

    def test_replan_to_nothing_must_cite_the_item(self):
        o = self.make()
        self.on_main(item())
        self.feature(o, state="building", pr=None)
        w = {"id": "wake-architect-stall_resolver-x-1", "agent": "architect",
             "event": replan.EVENT, "feature_id": FID}
        self.write(o, {"tasks": []}, FID)
        ok, errs = replan.ingest(o.flow, w)
        self.assertFalse(ok)
        self.assertIn("must cite", errs[0])


class Closure(Case):
    BR = "feat/" + FID

    def route(self, o, summary, open_parts=None):
        self.feature(o, state="integrating", pr=None)
        o.store.add_task(FID + ".adr", "daw", "architect", feature_id=FID,
                         state="integrating")
        o.store.set_meta(f"ready:{FID}", json.dumps(
            {"summary": summary, "commit": "abc", "open_parts": open_parts}))
        self.forge.changed = {self.BR: ["brain/decisions/x.md"]}
        wt = o.worktrees.ensure("k", self.BR)
        ts = o.store.feature_tasks(FID)
        return closures.route(o, o.store.get_feature(FID), ts, wt, self.BR,
                              o.clock())

    def test_closure_that_does_not_cite_the_open_item_stays_partial(self):
        o = self.make()
        self.on_main(item())
        self.assertTrue(self.route(o, "ADR close-out, nothing to build"))
        f = o.store.get_feature(FID)
        self.assertEqual((f["state"], f["partial"]), ("closed", 1))
        e = closures.pending(o.store)[0]
        self.assertIn("did not cite", e["verdict"])
        self.assertIn("Progress item: " + FID, closures.report([e]))
        self.assertEqual([r["next"] for r in remainder.continuable(o.store)],
                         [FID + ".rest"])

    def test_closure_listing_open_parts_stays_partial(self):
        o = self.make()
        self.on_main(item())
        self.route(o, f"{FID}: codec seam on main",
                   ["Bounce window lossy formats"])
        self.assertTrue(o.store.get_feature(FID)["partial"])
        self.assertIn("Bounce window lossy formats",
                      catalogue.open_parts(o.store, FID))
        self.assertIn("- Open part: Bounce window lossy formats",
                      closures.report(closures.pending(o.store)))

    def test_cited_closure_with_nothing_open_closes(self):
        o = self.make()
        self.on_main(item())
        self.route(o, f"{FID} already on main (#740, #765)", [])
        f = o.store.get_feature(FID)
        self.assertEqual((f["state"], f["partial"]), ("closed", 0))
        self.tick(o)
        self.assertFalse(o.store.get_feature(FID)["partial"])


if __name__ == "__main__":
    unittest.main()
