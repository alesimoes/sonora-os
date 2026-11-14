import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

import support  # noqa: F401  (puts tools/ on sys.path)
from harness import retro, retro_ledger, retro_report

TOOLS = support.TOOLS
DAY = 86400.0
NOW = 1_800_000_000.0


class Log(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.ledger_path = os.path.join(self.dir, "retro", "ledger.json")

    def log(self, *events, name="events.jsonl"):
        with open(os.path.join(self.dir, name), "a", encoding="utf-8") as f:
            for ts, task, kind, detail in events:
                f.write(json.dumps({"ts": ts, "task_id": task, "kind": kind,
                                    "detail": detail}) + "\n")

    def runs(self, n, at):
        self.log(*[(at + i, f"t{i}", "launched", "x") for i in range(n)])

    def sid(self):
        return retro.sig_id(retro.signature(
            "run_failed", "invalid file: adr path must contain ADR-01"))

    def adr(self, ts, task, n=175, attempt=1, name="events.jsonl"):
        self.log((ts, task, "run_failed",
                  f"invalid file: adr path must contain ADR-0{n} (#{attempt})"),
                 name=name)


class Signature(unittest.TestCase):
    def test_numbers_attempts_and_ids_fold_together(self):
        a = retro.signature("run_failed",
                            "invalid file: adr path must contain ADR-0175 (#1)")
        b = retro.signature("run_failed",
                            "invalid file: adr path must contain ADR-0198 (#3)")
        self.assertEqual(a, b)
        self.assertEqual(a, "run_failed: invalid file: adr path must "
                            "contain adr-#")

    def test_paths_and_shas(self):
        s = retro.signature("launch_failed", "fatal: C:\\source\\sound\\.claude"
                            "\\worktrees\\agent-a7018d355a2572f2a busy at 93f79e6d")
        self.assertEqual(s, "launch_failed: fatal: <path> busy at <sha>")

    def test_claim_denials_group_by_area(self):
        a = retro.signature("claim_denied", json.dumps(
            [{"path": "ui/qt/tests/test_import.cpp", "owner": "eng-9"}]))
        b = retro.signature("claim_denied", json.dumps(
            [{"path": "ui/qt/src/view.cpp", "owner": "eng-2"}]))
        self.assertEqual(a, b)
        self.assertIn("ui/qt", a)

    def test_long_details_are_cut(self):
        s = retro.signature("plan_invalid", "x " * 500)
        self.assertLessEqual(len(s), len("plan_invalid: ") + retro.MAX_SIG)


class Mine(Log):
    def test_rotations_are_read_and_window_applies(self):
        self.adr(NOW - 10 * DAY, "old")
        self.adr(NOW - 2 * DAY, "a", name="events.1.jsonl")
        self.adr(NOW - DAY, "b")
        self.log((NOW - DAY, "c", "launched", ""))
        with open(os.path.join(self.dir, "events.jsonl"), "a") as f:
            f.write('{"ts": 1, "kind": "run_f')  # torn line
        ev = retro.read_events(self.dir, NOW - 7 * DAY, NOW)
        self.assertEqual(retro.runs_in(ev), 1)
        (c,) = retro.mine(ev).values()
        self.assertEqual((c["count"], sorted(c["tasks"])), (2, ["a", "b"]))

    def test_recurring_needs_two_tasks_or_three_events(self):
        self.adr(NOW - 5, "a")
        self.log((NOW - 4, "x", "pre_pr_failed", "pre-pr: FAIL: whitespace"))
        self.log((NOW - 3, "a", "launched", ""))  # not a failure kind
        self.adr(NOW - 2, "b")
        got = retro.recurring(retro.mine(retro.read_events(self.dir)))
        self.assertEqual([c["kind"] for c in got], ["run_failed"])

    def test_where_points_at_the_waking_role(self):
        self.adr(NOW - 5, "wake-architect-plan_request-time.elastic-3")
        self.adr(NOW - 4, "wake-architect-plan_request-ui.import-4")
        (c,) = retro.mine(retro.read_events(self.dir)).values()
        self.assertTrue(retro.where(c).startswith(".claude/agents/architect.md"))
        c["tasks"] = {"wake-code-reviewer-plan_request-x-1"}
        self.assertIn("code-reviewer.md", retro.where(c))
        c["tasks"] = {"feature.a", "feature.b"}
        self.assertEqual(retro.where(c), retro.FAILURE_KINDS["run_failed"])


class Ledger(Log):
    def test_accept_stores_the_baseline_rate(self):
        self.runs(40, NOW - 3 * DAY)
        for i in range(8):
            self.adr(NOW - DAY + i, f"t{i}")
        led = {}
        e = retro_ledger.accept(led, self.dir, self.sid(), "PR #1", now=NOW)
        self.assertEqual(e["baseline"], {"count": 8, "runs": 40, "rate": 0.2})
        with self.assertRaises(KeyError):
            retro_ledger.accept(led, self.dir, "deadbeef", "x", now=NOW)

    def accepted(self):
        self.runs(40, NOW - 3 * DAY)
        for i in range(8):
            self.adr(NOW - DAY + i, f"t{i}")
        led = {}
        return led, retro_ledger.accept(led, self.dir, self.sid(), "PR #1",
                                        now=NOW)

    def test_measuring_until_enough_runs(self):
        _, e = self.accepted()
        self.runs(10, NOW + 10)
        word, line = retro_ledger.verdict(e, self.dir, now=NOW + DAY)
        self.assertEqual(word, "measuring")
        self.assertIn("10/30 runs", line)

    def test_keep_when_the_rate_halves(self):
        _, e = self.accepted()
        self.runs(40, NOW + 10)
        self.adr(NOW + 100, "late")
        self.assertEqual(retro_ledger.verdict(e, self.dir, NOW + DAY)[0], "keep")

    def test_rethink_when_it_did_not_fall(self):
        _, e = self.accepted()
        self.runs(40, NOW + 10)
        for i in range(9):
            self.adr(NOW + 100 + i, f"late{i}")
        self.assertEqual(retro_ledger.verdict(e, self.dir, NOW + DAY)[0],
                         "rethink")

    def test_reject_is_remembered_and_flagged_when_recurring(self):
        led, _ = self.accepted()
        retro_ledger.reject(led, self.dir, self.sid(), "daemon bug", now=NOW)
        retro_ledger.save(self.ledger_path, led)
        led = retro_ledger.load(self.ledger_path)
        self.assertEqual(led[self.sid()]["status"], "rejected")
        text = retro_report.render(self.dir, led, days=7, now=NOW + 60)
        self.assertIn("Rejected because: daemon bug", text)
        self.assertNotIn(f"### `{self.sid()}`", text)


class Report(Log):
    def test_report_lists_proposals_with_where(self):
        self.runs(5, NOW - DAY)
        self.adr(NOW - 50, "wake-architect-plan_request-a-1")
        self.adr(NOW - 40, "wake-architect-plan_request-b-2")
        text = retro_report.render(self.dir, {}, days=7, now=NOW)
        self.assertIn("5 runs launched", text)
        self.assertIn("run_failed: 2 events, 2 tasks", text)
        self.assertIn(".claude/agents/architect.md", text)

    def test_cli_round_trip(self):
        def run(*args):
            return subprocess.run(
                [sys.executable, os.path.join(TOOLS, "retro.py"),
                 "--events", self.dir, "--ledger", self.ledger_path, *args],
                capture_output=True, text=True, timeout=30)
        now = time.time()  # the CLI reads the real clock
        self.runs(40, now - 3 * DAY)
        self.adr(now - 60, "a")
        self.adr(now - 30, "b")
        r = run("report")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn(f"### `{self.sid()}`", r.stdout)
        r = run("accept", self.sid(), "--note", "PR #9")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("measuring", run("verdict").stdout)
        self.assertEqual(run("accept", "deadbeef", "--note", "x").returncode, 1)


if __name__ == "__main__":
    unittest.main()
