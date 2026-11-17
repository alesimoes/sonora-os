"""merged_at / closed_at are stamped once, on entry into the state
(2026-11-14: `updated` moved on every write, so a reopen looked like a
merge)."""
import unittest

import support
from harness import feature_stamps


class Pure(unittest.TestCase):
    def test_only_the_entry_into_merged_or_closed_is_stamped(self):
        st = feature_stamps.with_end_stamp
        self.assertEqual(st({"state": "pr_open"}, {"state": "merged"}, 5),
                         {"state": "merged", "merged_at": 5})
        self.assertEqual(st({"state": "planning"}, {"state": "closed"}, 6),
                         {"state": "closed", "closed_at": 6})
        self.assertEqual(st({"state": "merged"}, {"state": "merged"}, 7),
                         {"state": "merged"})
        self.assertEqual(st({"state": "merged"}, {"partial": 1}, 7),
                         {"partial": 1})
        self.assertEqual(st(None, {"state": "merged"}, 7), {"state": "merged"})

    def test_legacy_rows_have_no_merge_time(self):
        self.assertIsNone(feature_stamps.merged_at(
            {"state": "merged", "updated": 9}))
        self.assertEqual(feature_stamps.ended_at(
            {"state": "merged", "updated": 9}), 9)
        self.assertEqual(feature_stamps.ended_at(
            {"state": "closed", "closed_at": 3, "updated": 9}), 3)


class Store(support.DaemonCase):
    def test_reopen_does_not_move_merged_at(self):
        o = self.make(floors={"daw": 0})
        s = o.store
        s.add_feature("f", "daw")
        s.set_feature("f", state="merged", pr=1)
        at = s.get_feature("f")["merged_at"]
        self.assertIsNotNone(at)
        self.clock.offset += 3600
        s.set_feature("f", partial=1)
        f = s.get_feature("f")
        self.assertEqual(f["merged_at"], at)
        self.assertGreater(f["updated"], at)

    def test_closure_stamps_closed_at(self):
        o = self.make(floors={"daw": 0})
        o.store.add_feature("f", "daw")
        o.store.set_feature("f", state="closed")
        self.assertIsNotNone(o.store.get_feature("f")["closed_at"])
        self.assertIsNone(o.store.get_feature("f")["merged_at"])


if __name__ == "__main__":
    unittest.main()
