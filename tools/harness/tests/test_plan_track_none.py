"""2026-11-18: tick step `plan` failed every tick with
"TypeError: '<' not supported between instances of 'str' and 'NoneType'".
hw_defer queued a `.simulation` work task copying the track of the
architect wake it settled, and wakes carry no track; the scheduler then
sorted its per-track engineer queues with None among the track names."""
import unittest

import support
from harness import hw_defer
from test_daemon_unit import Base, plan


class PlanSurvivesTrackNone(Base):
    def test_engineer_task_without_track_does_not_break_plan(self):
        self.s.add_task("a.impl", "daw", "rt-engineer", files=["a/**"])
        self.s.add_task("f.simulation", None, "tester")
        p = plan(self.s)
        launched = {x.task_id for x in p.launches}
        self.assertIn("a.impl", launched)
        self.assertIn("f.simulation", launched)


class SimulationTakesTheFeatureTrack(support.DaemonCase):
    def test_sim_task_of_a_wake_gets_the_feature_track(self):
        o = self.make(dry_run=True, floors={"plugin": 0})
        o.store.add_feature("mix.rest2", "plugin")
        o.store.add_task("wake-architect-mix.rest2", None, "architect",
                         kind="wake", state="blocked", feature_id="mix.rest2")
        t = o.store.get_task("wake-architect-mix.rest2")
        tid = hw_defer._queue_sim(o, t, "only the hardware run is left")
        self.assertEqual(o.store.get_task(tid)["track"], "plugin")


if __name__ == "__main__":
    unittest.main()
