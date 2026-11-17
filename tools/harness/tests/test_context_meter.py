import json
import os
import shutil
import tempfile
import unittest
from unittest import mock

import support  # noqa: F401  (puts tools/ on sys.path)
from harness import context_meter as cm
from stub_broker import StubBroker
from test_clients import cli


def entry(tokens, model="claude-sonnet-5-5", kind="assistant"):
    return json.dumps({"type": kind, "message": {"model": model, "usage": {
        "input_tokens": 10, "cache_read_input_tokens": tokens - 30,
        "cache_creation_input_tokens": 15, "output_tokens": 5}}})


class Base(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.transcript = os.path.join(self.dir, "s.jsonl")
        self.state = os.path.join(self.dir, "context.json")
        env = mock.patch.dict(os.environ, {"SONORA_CONTEXT_WINDOW": ""})
        env.start()
        self.addCleanup(env.stop)

    def write(self, *lines):
        with open(self.transcript, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")


class Measure(Base):
    def test_newest_assistant_usage_is_the_size(self):
        self.write(entry(50_000), json.dumps({"type": "user"}), entry(90_000))
        self.assertEqual(cm.measure(self.transcript),
                         (90_000, "claude-sonnet-5-5"))

    def test_torn_lines_and_entries_without_usage_are_skipped(self):
        self.write(entry(40_000), json.dumps({"type": "assistant",
                                              "message": {}}), '{"type": "ass')
        self.assertEqual(cm.measure(self.transcript)[0], 40_000)

    def test_missing_file_or_no_usage_is_none(self):
        self.assertIsNone(cm.measure(os.path.join(self.dir, "none.jsonl")))
        self.write(json.dumps({"type": "user"}))
        self.assertIsNone(cm.measure(self.transcript))

    def test_only_the_tail_is_read(self):
        big = json.dumps({"type": "user", "pad": "x" * 1000})
        self.write(entry(70_000), *[big] * 400, entry(20_000))
        with mock.patch.object(cm, "TAIL_BYTES", 4096):
            self.assertEqual(cm.measure(self.transcript)[0], 20_000)

    def test_window_override(self):
        self.assertEqual(cm.window(), 200_000)
        with mock.patch.dict(os.environ, {"SONORA_CONTEXT_WINDOW": "1000000"}):
            self.assertEqual(cm.window(), 1_000_000)
        with mock.patch.dict(os.environ, {"SONORA_CONTEXT_WINDOW": "big"}):
            self.assertEqual(cm.window(), 200_000)


class Notice(Base):
    def test_quiet_below_the_first_band(self):
        self.write(entry(100_000))
        self.assertEqual(cm.notice(self.transcript, self.state, now=1), "")
        with open(self.state, encoding="utf-8") as f:
            doc = json.load(f)
        self.assertEqual((doc["pct"], doc["tokens"], doc["at"]),
                         (50, 100_000, 1))

    def test_each_band_speaks_once(self):
        self.write(entry(130_000))
        first = cm.notice(self.transcript, self.state)
        self.assertIn("~65% full", first)
        self.assertIn("update the handoff", first)
        self.assertEqual(cm.notice(self.transcript, self.state), "")
        self.write(entry(170_000))
        second = cm.notice(self.transcript, self.state)
        self.assertIn("critical", second)
        self.assertIn("Write the handoff now", second)
        self.assertEqual(cm.notice(self.transcript, self.state), "")

    def test_after_compaction_a_band_is_not_repeated(self):
        self.write(entry(130_000))
        cm.notice(self.transcript, self.state)
        self.write(entry(30_000))
        self.assertEqual(cm.notice(self.transcript, self.state), "")
        self.write(entry(125_000))
        self.assertEqual(cm.notice(self.transcript, self.state), "")

    def test_jump_straight_to_critical(self):
        self.write(entry(190_000))
        self.assertIn("critical", cm.notice(self.transcript, self.state))
        self.assertEqual(cm.notice(self.transcript, self.state), "")

    def test_state_beside_the_result_file(self):
        res = os.path.join(self.dir, "run", "result.json")
        with mock.patch.dict(os.environ, {"SONORA_RESULT_PATH": res}):
            self.assertEqual(cm.state_path(),
                             os.path.join(self.dir, "run", "context.json"))
        with mock.patch.dict(os.environ, {"SONORA_RESULT_PATH": ""}):
            self.assertIsNone(cm.state_path())


class InboxHook(Base):
    """The hook the launcher wires: messages and the meter, as
    additionalContext under the calling event."""

    def setUp(self):
        super().setUp()
        self.b = StubBroker()
        self.addCleanup(self.b.stop)

    def hook(self, **data):
        return cli(self.b.port, "inbox", "--brief", "--hook",
                   stdin=json.dumps(data))

    def test_meter_line_reaches_the_model(self):
        self.write(entry(150_000))
        with mock.patch.dict(os.environ, {"SONORA_RESULT_PATH": os.path.join(
                self.dir, "result.json")}):
            r = self.hook(hook_event_name="PostToolUse",
                          transcript_path=self.transcript)
        out = json.loads(r.stdout)["hookSpecificOutput"]
        self.assertEqual(out["hookEventName"], "PostToolUse")
        self.assertIn("~75% full", out["additionalContext"])

    def test_messages_and_meter_together_under_prompt_submit(self):
        self.write(entry(150_000))
        self.b.put("eng-1", 17, body="broken test")
        r = self.hook(hook_event_name="UserPromptSubmit",
                      transcript_path=self.transcript)
        out = json.loads(r.stdout)["hookSpecificOutput"]
        self.assertEqual(out["hookEventName"], "UserPromptSubmit")
        self.assertIn("~75% full", out["additionalContext"])
        self.assertIn("17 bug from tester-1: broken test",
                      out["additionalContext"])

    def test_bad_transcript_never_costs_the_mail(self):
        self.b.put("eng-1", 18, body="ping")
        r = self.hook(transcript_path=os.path.join(self.dir, "missing"))
        self.assertEqual(r.returncode, 0)
        self.assertIn("18 bug", r.stdout)

    def test_meter_works_with_the_broker_down(self):
        self.write(entry(150_000))
        port = self.b.port
        self.b.stop()
        r = cli(port, "inbox", "--brief", "--hook", stdin=json.dumps(
            {"transcript_path": self.transcript}))
        self.assertEqual(r.returncode, 0)
        self.assertIn("~75% full", r.stdout)


class LauncherWiring(unittest.TestCase):
    def test_hook_uses_inbox_not_recv(self):
        from harness import launcher
        hooks = launcher.hook_settings("harness.py")["hooks"]
        for event in ("PostToolUse", "UserPromptSubmit"):
            cmd = hooks[event][0]["hooks"][0]["command"]
            self.assertIn("inbox --brief --hook", cmd)
            self.assertNotIn(" recv ", cmd)


if __name__ == "__main__":
    unittest.main()
