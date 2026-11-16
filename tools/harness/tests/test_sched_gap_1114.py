"""2026-11-14, 21:55: 7 of 12 seats used while tasks sat for hours under
'scheduler gap: no eligible task'. One class per cause, each on a state
shaped like the live rows."""
import json
import os
import unittest

import support  # noqa: F401  (sets sys.path)
from harness import scheduler, stall_resolver, supervisor_checks, triage, \
    triage_sweep
from harness.scheduler import HOLD
from test_daemon_unit import Base, plan, run
import test_supervisor as ts


class MergedSliceDoesNotStandForTheFeature(Base):
    """system.hardening.ro_root: .docs merged in #730; a .closure slice was
    added later and reached integrating. The merged .docs stayed the
    feature's first task, so no integrator ever launched (9 h 41)."""

    def ro_root(self, last="integrating"):
        self.s.add_task("ro.docs", "os", "distro-engineer", state="merged",
                        feature_id="ro", files=["docs/ro.md"])
        self.s.add_task("ro.closure", "os", "distro-engineer", state=last,
                        feature_id="ro", files=["iso/ro/**"])

    def test_integrator_launches_past_a_merged_first_slice(self):
        self.ro_root()
        p = plan(self.s)
        self.assertIn(("ro.closure", "integrator"),
                      [(x.task_id, x.kind) for x in p.launches])

    def test_fixer_launches_past_a_merged_first_slice(self):
        self.ro_root(last="ci_fix")
        p = plan(self.s)
        self.assertIn(("ro.closure", "fixer"),
                      [(x.task_id, x.kind) for x in p.launches])

    def test_unfinished_sibling_still_holds_the_integrator(self):
        self.ro_root()
        self.s.add_task("ro.tests", "os", "distro-engineer", state="qa",
                        feature_id="ro", files=["iso/t/**"])
        p = plan(self.s, cfg=scheduler.Config(max_testers=0))
        self.assertNotIn("integrator", [x.kind for x in p.launches])
        self.assertIn("ro.tests (qa)", p.why["ro.closure"])


class ReadyFeatureIgnoresMergedSlices(ts.Case):
    def test_closure_after_a_merged_round_is_ready_for_its_pr(self):
        s = self.o.store
        s.add_feature("ro", "os", branch="feat/ro")
        s.add_task("ro.docs", "os", "distro-engineer", state="merged",
                   feature_id="ro", files=["docs/ro.md"])
        s.add_task("ro.closure", "os", "distro-engineer", state="integrating",
                   feature_id="ro", files=["iso/ro/**"])
        s.set_task("ro.closure", integrated=1)
        ready = [(f["id"], [t["id"] for t in tasks])
                 for f, tasks in self.o._ready_features()]
        self.assertEqual([("ro", ["ro.closure"])], ready)


class TesterLimitIsNamed(Base):
    """logic.chords.panel, plugins.host.editors.ui, preferences.rest.engine
    and .ui sat in qa while the tester cap was full and seats were free; the
    alert read the track's gap instead."""

    def test_qa_task_over_the_tester_limit_says_so(self):
        for i in range(3):
            self.s.add_task(f"q{i}", "daw", "ui-engineer", state="qa")
        busy = [run(f"x{i}", "tester") for i in range(2)]
        p = plan(self.s, busy, scheduler.Config(max_testers=2))
        self.assertEqual([], [x for x in p.launches if x.kind == "tester"])
        self.assertEqual("tester limit 2/2 reached", p.why["q0"])

    def test_daemon_config_lets_testers_use_free_seats(self):
        path = os.path.join(os.path.dirname(__file__), "..", "..", "..",
                            "planning", "orchestrator", "orchestrator.toml")
        cfg = scheduler.load_config(path, env={})
        if scheduler.tomllib is None:
            self.skipTest("tomllib needs Python 3.11")
        self.assertGreater(cfg.max_testers, 4)
        self.assertLessEqual(cfg.max_testers, cfg.cap)


class DependencyWaitIsNamed(Base):
    """plugins.host.oop.r1114.adr, plugins.host.editors.engine and
    logic.live_loops.e2e-tests: queued with a dependency still in qa or
    bugfix; 'no eligible task' hid which one."""

    def test_queued_task_names_its_open_dependency(self):
        self.s.add_task("oop.excused", "daw", "rt-engineer", state="qa",
                        feature_id="oop", files=["engine/x/**"])
        self.s.add_task("oop.adr", "daw", "rt-engineer", feature_id="oop",
                        depends_on=["oop.excused"], files=["brain/a.md"])
        p = plan(self.s, cfg=scheduler.Config(max_testers=0))
        self.assertEqual("waits for dependency oop.excused (qa)",
                         p.why["oop.adr"])

    def test_held_task_says_it_is_held(self):
        self.s.add_task("st.bind", "daw", "ui-engineer", feature_id="st",
                        files=["ui/st/**"])
        self.s.set_task("st.bind", not_before=HOLD)
        self.assertIn("held", plan(self.s).why["st.bind"])

    def test_claimed_files_name_the_holder(self):
        self.s.add_task("a.one", "daw", "ui-engineer", state="integrating",
                        feature_id="a", files=["ui/shared/**"])
        self.s.add_task("b.two", "daw", "ui-engineer", feature_id="b",
                        files=["ui/shared/x.cpp"])
        self.assertEqual("files claimed by a.one", plan(self.s).why["b.two"])


class StallTextUsesTheTaskReason(ts.Case):
    def test_stall_reason_prefers_the_scheduler_reason(self):
        s = self.o.store
        s.add_task("ch.panel", "daw", "ui-engineer", state="qa",
                   feature_id="ch", files=["ui/ch/**"])
        self.o.last_gaps = {"daw": "no eligible task"}
        self.o.last_why = {"ch.panel": "tester limit 4/4 reached"}
        t = s.get_task("ch.panel")
        why = supervisor_checks._why_not_launched(self.sv, t, self.now())
        self.assertEqual("not launched: tester limit 4/4 reached", why)
        self.assertIn("tester limit", stall_resolver._why(self.sv,
                                                           "ch.panel"))

    def test_stall_reason_falls_back_to_the_track_gap(self):
        s = self.o.store
        s.add_task("lone", "daw", "ui-engineer", files=["ui/l/**"])
        self.o.last_gaps = {"daw": "no eligible task"}
        self.o.last_why = {}
        why = supervisor_checks._why_not_launched(
            self.sv, s.get_task("lone"), self.now())
        self.assertEqual("scheduler gap: no eligible task", why)


class HoldOnClosedFeatureIsReleased(ts.Case):
    """ui.editing.smart_tool.bind and grid_nudge.nudge_hookup were held
    until ui.editing.selection merged; selection was closed (its closure
    batched), so the hold was forever until the coordinator released it."""

    def held_on(self, dep_state):
        s = self.o.store
        s.add_feature("sel", "daw")
        if dep_state == "closed":
            # Its closure was batched: the work is on main.
            s.add_task("sel.ui", "daw", "ui-engineer", feature_id="sel",
                       files=["ui/sel/**"])
            s.advance("sel.ui", "closed", note="closure recorded; no PR "
                      "(batched in the closures PR)")
        s.set_feature("sel", state=dep_state)
        s.add_feature("st", "daw", branch="feat/st", plan_path="p.md")
        s.add_task("st.bind", "daw", "ui-engineer", feature_id="st",
                   files=["ui/st/**"])
        s.set_task("st.bind", not_before=HOLD)
        path = self.o.flow.accepted_plan_file("st")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            json.dump({"depends_on_feature": "sel", "tasks": []}, f)
        self.o.flow._release_holds()
        return s.get_task("st.bind")["not_before"]

    def test_closed_dependency_releases_the_hold(self):
        self.assertEqual(0, self.held_on("closed"))

    def test_merged_dependency_releases_the_hold(self):
        self.assertEqual(0, self.held_on("merged"))

    def test_open_dependency_keeps_the_hold(self):
        self.assertGreaterEqual(self.held_on("building"), HOLD)


class BuildLockWaitIsRetried(ts.Case):
    """ampcab.artist_tone.tests and logic.chords.tests blocked because their
    micro build sat in the build-slot queue; classed "other", nobody
    retried them, and both features' integrators waited for hours."""

    TONE = ("Added plugins/analyze/tests/test_tone_check.cpp. Not built: "
            "tools/micro-build.sh --no-rtsan waited on the heavy lock through "
            "three 10-minute cycles behind other agents' builds and never "
            "started, so analyze_tone_check has not run green.")
    CHORDS = ("Accept-case tests are in ui/qt/tests/test_chord_track.cpp. "
              "Temp local wiring was tried and reverted; the micro build "
              "queued behind the machine lock and was not collected.")

    def test_lock_wait_notes_are_infra(self):
        self.assertEqual("infra", triage.classify("engineer", self.TONE))
        self.assertEqual("infra", triage.classify("engineer", self.CHORDS))

    def test_a_failing_test_is_not_infra(self):
        self.assertIsNone(triage.classify(
            "engineer", "test_lock_free_queue fails: wrong order"))

    def test_sweep_requeues_the_blocked_slice(self):
        s = self.o.store
        s.add_task("at.tests", "plugin", "dsp-engineer", state="building",
                   files=["plugins/analyze/tests/test_tone_check.cpp"])
        s.advance("at.tests", "blocked", note=self.TONE)
        triage_sweep.sweep(self.o, 100.0)
        t = s.get_task("at.tests")
        self.assertEqual("building", t["state"])
        self.assertEqual(100.0 + triage.RETRY_S, t["not_before"])


if __name__ == "__main__":
    unittest.main()
