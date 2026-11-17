"""Testers, fixers and integrators serve built work first come, first served.

2026-11-14: a task's priority is its slice order inside its own feature
(flow.py, priority=row["order"]). The scheduler sorted every candidate by
it, so logic.live_loops.ui-grid (slice 4) sat in qa for over two hours while
slices 1-3 of features that reached qa later took each of the four tester
seats; plugins.host.editors.ui (slice 3) waited four hours the same way.
"""
import os
import shutil
import tempfile
import unittest

import support  # noqa: F401  (sets sys.path)
from harness import scheduler
from harness.store import Store

T0 = 1_000_000.0


class Clock:
    def __init__(self):
        self.now = T0

    def __call__(self):
        return self.now


class QaQueueOrder(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="orch-fifo-")
        self.clock = Clock()
        self.s = Store(os.path.join(self.tmp, "s.json"), clock=self.clock)

    def tearDown(self):
        self.s.close()
        shutil.rmtree(self.tmp, ignore_errors=True)

    def to_state(self, tid, at, priority, states=("building", "qa")):
        self.clock.now = T0
        self.s.add_task(tid, "daw", "ui-engineer", feature_id=tid + ".f",
                        priority=priority)
        self.clock.now = at
        for st in states:
            self.s.advance(tid, st)

    def launches(self, **cfg):
        self.clock.now = T0 + 10_000
        c = scheduler.Config(cap=10, **cfg)
        return [x.task_id for x in scheduler.plan(
            self.s.tasks(), [], c, self.clock.now).launches
            if x.kind in ("tester", "fixer", "integrator")]

    def test_earlier_qa_entry_wins_over_a_lower_slice_order(self):
        self.to_state("late-slice", T0 + 100, priority=4)
        self.to_state("early-slice", T0 + 200, priority=1)
        self.assertEqual(["late-slice"], self.launches(max_testers=1))

    def test_later_activity_on_a_waiting_task_keeps_its_place(self):
        self.to_state("waiting", T0 + 100, priority=4)
        self.to_state("newer", T0 + 200, priority=1)
        self.clock.now = T0 + 300
        self.s.set_task("waiting", note="touched")  # bumps updated only
        self.assertEqual(["waiting"], self.launches(max_testers=1))

    def test_urgent_negative_priority_still_goes_first(self):
        self.to_state("normal", T0 + 100, priority=1)
        self.to_state("nightly", T0 + 200, priority=-1)
        self.assertEqual(["nightly"], self.launches(max_testers=1))

    def test_fixers_are_served_in_arrival_order_too(self):
        path = ("building", "qa", "integrating", "pr_open", "ci_fix")
        self.to_state("red-first", T0 + 100, priority=3, states=path)
        self.to_state("red-later", T0 + 200, priority=1, states=path)
        self.assertEqual(["red-first"], self.launches(max_fixers=1))

    def test_rows_from_before_state_since_fall_back_to_updated(self):
        self.to_state("old-row", T0 + 100, priority=4)
        self.to_state("new-row", T0 + 200, priority=1)
        self.s.set_task("old-row", state_since=None)
        self.clock.now = T0 + 100
        self.s.set_task("old-row", note="")  # updated = qa entry, as before
        self.assertEqual(["old-row"], self.launches(max_testers=1))


if __name__ == "__main__":
    unittest.main()
