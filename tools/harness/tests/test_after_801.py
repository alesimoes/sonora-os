"""Review of #801 (2026-11-14): two blocking defects and two cheap ones.

B1: the build-lock-wait infra branch swallowed real failures that merely
mentioned the lock, and an infra block was retried for ever (the sweep and
the result path both requeued it, attempts reset each time).
B2: _watch_pr and _rep_task took a merged first slice as the feature, so a
PR #801 newly lets open for such a feature was never polled.
Also: stall texts skip merged slices; a hold is released only when its
closed dependency's work really landed."""
import json
import os
import unittest

import support  # noqa: F401  (sets sys.path)
from harness import hold_check, stall_check, triage, triage_sweep
from harness.scheduler import HOLD
import test_supervisor as ts

TONE = ("Added plugins/analyze/tests/test_tone_check.cpp. Not built: "
        "tools/micro-build.sh --no-rtsan waited on the heavy lock through "
        "three 10-minute cycles behind other agents' builds and never "
        "started, so analyze_tone_check has not run green.")

FAILURES_THAT_MENTION_THE_LOCK = (
    "ctest: 3 tests failed (test_chord_track, test_chord_lane, "
    "test_chord_io); the second run waited on the build lock",
    "ui/qt/CMakeLists.txt does not include chords.cmake, so the chord "
    "tests are not built; the micro build queued behind the machine lock",
    "Build failed: undefined reference to `sonora::chords::parse'; it was "
    "stuck in the build slot queue earlier",
    "error: no member named 'lane' in 'ChordTrack'; waiting for the build "
    "lock took 20 minutes",
)


class LockWaitDoesNotHideAFailure(unittest.TestCase):
    def test_a_real_failure_is_not_infra(self):
        for note in FAILURES_THAT_MENTION_THE_LOCK:
            with self.subTest(note=note[:40]):
                self.assertNotEqual("infra",
                                    triage.classify("engineer", note))

    def test_a_pure_lock_wait_is_still_infra(self):
        self.assertEqual("infra", triage.classify("engineer", TONE))

    def test_other_infra_classes_are_unchanged(self):
        self.assertEqual("infra", triage.classify(
            "engineer", "tests failed to start: WinError 10061"))


class InfraRetriesAreBounded(ts.Case):
    def blocked_task(self, marks):
        s = self.o.store
        s.add_task("at.tests", "plugin", "dsp-engineer", state="building",
                   files=["plugins/analyze/tests/test_tone_check.cpp"])
        note = triage.mark(TONE, "infra", marks) if marks else TONE
        s.set_task("at.tests", note=note)
        return s.get_task("at.tests")

    def test_under_the_cap_requeues(self):
        t = self.blocked_task(triage.INFRA_MAX - 1)
        self.assertTrue(triage.handle(self.o, t, "engineer", TONE, {}, 100.0))
        t = self.o.store.get_task("at.tests")
        self.assertEqual("building", t["state"])
        self.assertEqual(triage.INFRA_MAX, triage.count(t["note"], "infra"))

    def test_at_the_cap_blocks_with_cause_infra(self):
        t = self.blocked_task(triage.INFRA_MAX)
        self.assertTrue(triage.handle(self.o, t, "engineer", TONE, {}, 100.0))
        t = self.o.store.get_task("at.tests")
        self.assertEqual(("blocked", "infra"), (t["state"], t["cause"]))
        # The mark survives the block, so the sweep can count it.
        self.assertEqual(triage.INFRA_MAX, triage.count(t["note"], "infra"))
        self.assertIn(("lead", "task_blocked"),
                      [(m[0], m[1]) for m in self.o.broker.sent])

    def test_sweep_leaves_a_spent_infra_block_alone(self):
        s = self.o.store
        self.blocked_task(0)
        s.advance("at.tests", "blocked",
                  note=triage.mark(TONE, "infra", triage.INFRA_MAX))
        self.assertEqual(0, triage_sweep.sweep(self.o, 100.0))
        self.assertEqual("blocked", s.get_task("at.tests")["state"])

    def test_sweep_and_result_path_together_stop(self):
        s = self.o.store
        self.blocked_task(0)
        s.advance("at.tests", "blocked", note=TONE)
        now = 100.0
        for _ in range(3 * triage.INFRA_MAX):
            triage_sweep.sweep(self.o, now)
            t = s.get_task("at.tests")
            if t["state"] == "blocked":
                break
            # The relaunched run blocks on the lock again.
            self.o._on_agent_blocked(t, "engineer", {"summary": TONE}, now)
            now += 4000.0
            if s.get_task("at.tests")["state"] == "blocked":
                break
        t = s.get_task("at.tests")
        self.assertEqual(("blocked", "infra"), (t["state"], t["cause"]))
        self.assertEqual(0, triage_sweep.sweep(self.o, now + 4000.0))


class PrWatchedPastAMergedSlice(ts.Case):
    def open_pr(self):
        s = self.o.store
        s.add_feature("ro", "os", branch="feat/ro")
        s.add_task("ro.docs", "os", "distro-engineer", state="merged",
                   feature_id="ro", files=["docs/ro.md"])
        s.add_task("ro.impl", "os", "distro-engineer", state="pr_open",
                   feature_id="ro", files=["iso/ro/**"])
        s.set_feature("ro", pr=900, state="pr_open")
        s.set_task("ro.impl", pr=900)
        self.forge.prs[900] = {"branch": "feat/ro", "files": [],
                               "state": "open", "mergeable": "yes",
                               "checks": {"build": "pass"}}
        return s.get_feature("ro")

    def test_pr_status_is_polled(self):
        f = self.open_pr()
        polled = []
        real = self.forge.pr_status
        self.forge.pr_status = lambda n: polled.append(n) or real(n)
        self.o._watch_pr(f, self.o.clock())
        self.assertEqual([900], polled)

    def test_events_go_to_the_pending_slice(self):
        f = self.open_pr()
        self.assertEqual("ro.impl", self.o._rep_task(f))

    def test_stalled_pr_reads_the_pending_slice(self):
        f = self.open_pr()
        seen = []
        real = stall_check._waiting_since
        stall_check._waiting_since = lambda sv, t, now: seen.append(
            t["id"]) or 0
        try:
            stall_check.stalled_prs(self.sv, self.now())
        finally:
            stall_check._waiting_since = real
        self.assertEqual(["ro.impl"], seen)
        self.assertEqual("pr_open", f["state"])


class HoldReleasedOnlyWhenTheDependencyLanded(ts.Case):
    def held_on(self, note=None, dep_task_state="closed", cite=False):
        s = self.o.store
        s.add_feature("sel", "daw")
        s.add_task("sel.ui", "daw", "ui-engineer", feature_id="sel",
                   files=["ui/sel/**"])
        if dep_task_state == "merged":
            s.set_task("sel.ui", state="merged")
        else:
            s.advance("sel.ui", "closed", note=note)
        s.set_feature("sel", state="closed")
        if cite:
            s.set_meta("closure_cite:sel", "ui.editing.selection")
        s.add_feature("st", "daw", branch="feat/st", plan_path="p.md")
        s.add_task("st.bind", "daw", "ui-engineer", feature_id="st",
                   files=["ui/st/**"])
        s.set_task("st.bind", not_before=HOLD)
        path = self.o.flow.accepted_plan_file("st")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as fh:
            json.dump({"depends_on_feature": "sel", "tasks": []}, fh)
        self.o.flow._release_holds()
        return s.get_task("st.bind")["not_before"]

    def test_already_on_main_releases(self):
        self.assertEqual(0, self.held_on("already on main"))

    def test_closure_recorded_releases(self):
        self.assertEqual(0, self.held_on(
            "closure recorded; no PR (batched in the closures PR)"))

    def test_carried_pr_merged_releases(self):
        self.assertEqual(0, self.held_on("its work merged in PR #812 (x)"))

    def test_a_merged_slice_releases(self):
        self.assertEqual(0, self.held_on(dep_task_state="merged"))

    def test_closure_cite_releases(self):
        self.assertEqual(0, self.held_on("anything", cite=True))

    def test_pr_closed_without_merge_keeps_the_hold(self):
        self.assertGreaterEqual(
            self.held_on("PR #811 closed without merge"), HOLD)

    def test_console_close_keeps_the_hold_and_alerts(self):
        self.assertGreaterEqual(self.held_on("closed from the console"),
                                HOLD)
        stale = hold_check.stale_holds(self.o.store,
                                       self.o.flow.accepted_plan)
        self.assertEqual(["st"], [x[0] for x in stale])


if __name__ == "__main__":
    unittest.main()
