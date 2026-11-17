"""Testers and the build-slot queue. 2026-11-14: claude.assistant.assistant-ui
sat in qa 4.4 h with no tester. Testers were refused while 4 runs held or
waited on the build-slot lock, and engineers (never gated) kept that queue
full. The lock already serialises every build; testers queue on it too."""
import unittest

import support  # noqa: F401  (sets sys.path)
from harness import scheduler
from test_daemon_unit import Base, plan, run


class TesterGateTests(Base):
    def test_full_build_queue_does_not_starve_testers(self):
        for i in range(3):
            self.s.add_task(f"q{i}", "daw", "rt-engineer", state="qa")
        cfg = scheduler.Config(max_testers=2)
        b = [run(f"x{i}", "engineer", building=True) for i in range(6)]
        testers = [l for l in plan(self.s, b, cfg).launches
                   if l.kind == "tester"]
        self.assertEqual(len(testers), 2)   # max_testers still bounds them

    def test_running_testers_count_against_max_testers(self):
        self.s.add_task("q0", "daw", "rt-engineer", state="qa")
        cfg = scheduler.Config(max_testers=1)
        busy = [run("x", "tester", building=True)]
        self.assertEqual([], [l for l in plan(self.s, busy, cfg).launches
                              if l.kind == "tester"])


if __name__ == "__main__":
    unittest.main()
