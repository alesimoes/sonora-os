"""A live feature whose every slice is already on main is closed
(drivers.sync.clock, 2026-11-14: re-planned after its squash merge #614,
contract integrating, impl in qa and tests queued for 4 h, nothing to
merge)."""
import os
import shutil
import tempfile
import unittest

import support
from harness import feature_sync, forge, stale_feature
from test_forge_tip import commit, git

FID = "drivers.sync.clock"
SLICES = (("contract", "integrating"), ("impl", "qa"), ("tests", "queued"))


class Sweep(support.DaemonCase):
    def setUp(self):
        super().setUp()
        self.o = self.make(dry_run=True, floors={"os": 0})
        self.forge.tips, self.forge.changed, self.forge.off_main = {}, {}, {}

    def feature(self, slices=SLICES, state="qa"):
        prev = []
        for name, st in slices:
            tid, branch = f"{FID}.{name}", f"sub/{FID}/{name}"
            self.o.store.add_task(tid, "os", "driver-engineer", state=st,
                                  feature_id=FID, branch=branch,
                                  files=[f"drivers/clock/{name}.cpp"],
                                  depends_on=prev)
            prev = [tid]
            self.forge.tips[branch] = {"sha": name, "ts": 1.0,
                                       "subject": f"{FID}: {name}",
                                       "ref": "local"}
            self.forge.changed[branch] = [f"drivers/clock/{name}.cpp"]
        self.o.store.set_feature(FID, state=state)

    def sweep(self):
        self.clock.offset += stale_feature.SWEEP_EVERY_S + 1
        feature_sync.sync(self.o, self.o.clock())

    def states(self):
        return [t["state"] for t in self.o.store.feature_tasks(FID)]

    def test_every_slice_identical_to_main_closes_the_feature(self):
        self.feature()
        self.sweep()
        self.assertEqual(self.states(), ["closed"] * 3)
        self.assertEqual(self.o.store.get_feature(FID)["state"], "closed")

    def test_one_file_off_main_keeps_it_open(self):
        self.feature()
        self.forge.off_main[f"sub/{FID}/impl"] = ["drivers/clock/impl.cpp"]
        self.sweep()
        self.assertEqual(self.states(), ["integrating", "qa", "queued"])

    def test_a_branch_with_no_file_of_its_own_keeps_it_open(self):
        # A slice cut from main that has not started yet is new work.
        self.feature()
        self.forge.changed[f"sub/{FID}/tests"] = []
        self.sweep()
        self.assertEqual(self.states(), ["integrating", "qa", "queued"])

    def test_unknown_branch_keeps_it_open(self):
        self.feature()
        del self.forge.tips[f"sub/{FID}/tests"]
        self.sweep()
        self.assertEqual(self.states(), ["integrating", "qa", "queued"])

    def test_a_run_in_flight_keeps_it_open(self):
        self.feature()
        self.o.store.add_run(id="r1", task_id=f"{FID}.impl", role="tester",
                             name="tester-1", started=1.0)
        self.sweep()
        self.assertEqual(self.states(), ["integrating", "qa", "queued"])

    def test_a_feature_with_a_pr_is_left_to_its_pr(self):
        self.feature()
        self.o.store.set_feature(FID, pr=614)
        self.assertIsNone(stale_feature.stale(
            self.o, self.o.store.get_feature(FID)))

    def test_forge_error_keeps_it_open(self):
        self.feature()
        self.forge.fail.add("differs_from_main")
        self.sweep()
        self.assertEqual(self.states(), ["integrating", "qa", "queued"])

    def test_sweep_is_throttled(self):
        self.feature()
        self.o._stale_swept = self.o.clock()
        self.assertEqual(stale_feature.sweep(self.o, self.o.clock()), [])
        self.assertEqual(self.states(), ["integrating", "qa", "queued"])


class DiffersFromMain(unittest.TestCase):
    """The content test on real git: a squash merge puts the branch's files
    on main without its commits, as #614 did."""

    def setUp(self):
        self.repo = tempfile.mkdtemp(prefix="stale-")
        self.addCleanup(shutil.rmtree, self.repo, True)
        git(self.repo, "init", "-q", "-b", "main")
        commit(self.repo, "a", "first")
        git(self.repo, "checkout", "-q", "-b", "sub/x/impl")
        self.write("clock.cpp", "guard\n")
        git(self.repo, "add", "clock.cpp")
        git(self.repo, "commit", "-q", "-m", "x: guard")
        git(self.repo, "checkout", "-q", "main")
        self.g = forge.GhForge(self.repo)

    def write(self, name, text):
        with open(os.path.join(self.repo, name), "w", newline="\n") as f:
            f.write(text)

    def squash_merge(self):
        git(self.repo, "merge", "-q", "--squash", "sub/x/impl")
        git(self.repo, "commit", "-q", "-m", "x (#614)")

    def test_not_merged_differs(self):
        own = self.g.changed_files(None, "sub/x/impl")
        self.assertEqual(own, ["clock.cpp"])
        self.assertEqual(self.g.differs_from_main("sub/x/impl", own),
                         ["clock.cpp"])

    def test_squash_merged_is_identical_and_not_an_ancestor(self):
        self.squash_merge()
        tip = self.g.branch_tip("sub/x/impl")["sha"]
        self.assertFalse(self.g.is_ancestor(tip, "main"))
        own = self.g.changed_files(None, "sub/x/impl")
        self.assertEqual(self.g.differs_from_main("sub/x/impl", own), [])

    def test_main_moved_on_in_the_same_file_differs(self):
        self.squash_merge()
        self.write("clock.cpp", "guard v2\n")
        git(self.repo, "commit", "-q", "-am", "y: guard v2")
        self.assertEqual(self.g.differs_from_main("sub/x/impl",
                                                  ["clock.cpp"]),
                         ["clock.cpp"])

    def test_unknown_branch_is_none(self):
        self.assertIsNone(self.g.differs_from_main("sub/x/none", ["a"]))


if __name__ == "__main__":
    unittest.main()
