"""Version numbers for plans the ingest-time rule missed.

plugins.host.editors (2026-11-14) named kProtocolVersion only in its wire
task's accept line; nothing was reserved, the branch guessed 70 (held by
another feature) and the integrator's pre-pr would have failed every round.
"""
import json
import os
import unittest

import support
from harness import flow as flow_mod
from harness import plan_numbers
from harness.forge import ForgeError

FID = "plugins.host.editors"
ACCEPT = "kProtocolVersion bumped once to the reserved number"


def editors_plan():
    return {"reserved": {"adr": 214, "protocol": None, "formats": []},
            "tasks": [{"id": "wire", "title": "Editor commands on the wire",
                       "brief": "Rebase on main, confirm the protocol number",
                       "files": ["contracts/api/plugin_editor_commands.*"],
                       "accept": ["codec round trip tests pass", ACCEPT]}]}


class Needed(unittest.TestCase):
    def test_accept_line_naming_the_constant_needs_it(self):
        self.assertEqual(plan_numbers.needed(editors_plan()), ["protocol"])

    def test_junk_accept_is_ignored(self):
        p = editors_plan()
        p["tasks"][0]["accept"] = "kProtocolVersion"     # not a list
        self.assertEqual(plan_numbers.needed(p), [])
        p["tasks"][0]["accept"] = [None, 3]
        self.assertEqual(plan_numbers.needed(p), [])

    def test_missing_skips_what_is_held(self):
        p = editors_plan()
        self.assertEqual(plan_numbers.missing(p, {"protocol": None}),
                         ["protocol"])
        self.assertEqual(plan_numbers.missing(p, {"protocol": 73}), [])
        self.assertEqual(plan_numbers.missing(None, {"protocol": None}), [])


class Backfill(support.DaemonCase):
    def setup_feature(self, seed_fn="fixed"):
        o = self.make(floors={"plugin": 0}, seed_fn=seed_fn)
        path = o.flow.accepted_plan_file(FID)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as fh:
            json.dump(editors_plan(), fh)
        o.store.add_feature(FID, "plugin", plan_path=path)
        o.store.set_feature(FID, state="qa", adr_no=214)
        o.store.add_task(f"{FID}.wire", "plugin", "plugin-engineer",
                         files=["contracts/api/plugin_editor_commands.*"],
                         feature_id=FID, state="integrating")
        # Another feature already holds the number the branch guessed.
        o.store.reserve("protocol", o.flow.owner("ui.workflow.preferences"),
                        69)
        return o

    def run_backfill(self, o, now):
        plan_numbers.backfill(o.flow, now, flow_mod.ACTIVE)

    def test_accepted_plan_without_reservation_gets_the_next_number(self):
        o = self.setup_feature()
        self.run_backfill(o, 1000.0)
        self.assertEqual(o.flow.reserved_for(FID)["protocol"], 71)
        self.assertEqual(o.store.get_feature(FID)["protocol_no"], 71)
        self.assertEqual(o.store.get_task(f"{FID}.wire")["protocol_no"], 71)
        self.assertEqual(len(o.store.events(None, "numbers_backfilled")), 1)
        self.run_backfill(o, 1001.0)    # held now: nothing more
        self.assertEqual(len([r for r in o.store.reservations()
                              if r["kind"] == "protocol"]), 2)
        self.assertEqual(len(o.store.events(None, "numbers_backfilled")), 1)

    def test_flow_tick_runs_it(self):
        o = self.setup_feature()
        o.flow.tick(1000.0)
        self.assertEqual(o.flow.reserved_for(FID)["protocol"], 71)

    def test_finished_feature_is_left_alone(self):
        o = self.setup_feature()
        o.store.set_feature(FID, state="merged")
        self.run_backfill(o, 1000.0)
        self.assertIsNone(o.flow.reserved_for(FID)["protocol"])

    def test_failed_seed_read_reserves_nothing_and_waits(self):
        calls = []

        def seed(kind):
            calls.append(kind)
            raise ForgeError("gh down")
        o = self.setup_feature(seed_fn=seed)
        self.run_backfill(o, 1000.0)
        self.assertIsNone(o.flow.reserved_for(FID)["protocol"])
        self.assertEqual(len(o.store.events(None, "reserve_failed")), 1)
        self.run_backfill(o, 1000.0 + plan_numbers.BACKFILL_RETRY_S - 1)
        self.assertEqual(calls, ["protocol"])     # not hammered
        self.run_backfill(o, 1000.0 + plan_numbers.BACKFILL_RETRY_S + 1)
        self.assertEqual(calls, ["protocol", "protocol"])


if __name__ == "__main__":
    unittest.main()
