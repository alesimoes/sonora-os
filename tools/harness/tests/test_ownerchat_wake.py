"""wake of a merged/closed task: ignored, and the lead is woken once."""
import shutil
import tempfile
import unittest

import support  # noqa: F401  (sets sys.path)
from harness import ownerchat
from test_ownerchat import FakeOrch


class Orch(FakeOrch):
    def __init__(self, hdir, runs, tasks):
        super().__init__(hdir, runs, tasks)
        self.wakes = []

    def _ensure_wake(self, role, kind, detail, brief=None, feature=None,
                     body=None):
        if (role, kind, detail) not in self.wakes:   # wakes.is_pending's job
            self.wakes.append((role, kind, detail))


class WakeMerged(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp, True)

    def orch(self, state):
        runs = [{"name": "eng-1", "task_id": "t1", "ended": 400.0}]
        return Orch(self.tmp, runs, {"t1": {"state": state, "track": "daw",
                                            "feature_id": "f1"}})

    def test_merged_and_closed_are_ignored_with_one_lead_wake(self):
        for st in ("merged", "closed"):
            o = self.orch(st)
            run = o.store.runs[0]
            self.assertEqual(ownerchat.wake(o, run), "done_ignored")
            self.assertEqual(ownerchat.wake(o, run), "done_ignored")
            self.assertEqual(o.store.updates, [])
            self.assertEqual(o.wakes, [("lead", "pool_under_floor", "daw")])

    def test_blocked_stays_not_relaunchable(self):
        o = self.orch("blocked")
        self.assertEqual(ownerchat.wake(o, o.store.runs[0]), "not_relaunchable")
        self.assertEqual(o.wakes, [])


if __name__ == "__main__":
    unittest.main()
