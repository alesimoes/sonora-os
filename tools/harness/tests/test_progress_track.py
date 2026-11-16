"""`progress.py list --track daw|os|plugin` selects by the orchestrator
track of a module's owner; it returned nothing, so the lead saw no
candidates (2026-11-15)."""
import os
import sys
import unittest

import support  # noqa: F401  path setup

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
import progress  # noqa: E402


def data():
    def mod(mid, owner):
        return {"id": mid, "title": mid, "owner": owner, "items": [
            {"id": mid + ".i", "title": "t", "status": "todo",
             "size": "S", "phase": "1"}]}
    return {"fronts": [{"id": "f", "title": "F", "modules": [
        mod("a.daw", "rt-engineer (model squad), ui-engineer"),
        mod("b.os", "distro-engineer, rt-engineer"),
        mod("c.plug", "dsp-engineer")]}]}


class TrackFilter(unittest.TestCase):
    def listed(self, track):
        return progress.render_list(data(), True, track)

    def test_each_track_is_non_empty_and_exclusive(self):
        self.assertIn("a.daw.i", self.listed("daw"))
        self.assertIn("b.os.i", self.listed("os"))
        self.assertIn("c.plug.i", self.listed("plugin"))
        self.assertNotIn("b.os.i", self.listed("daw"))
        self.assertNotIn("c.plug.i", self.listed("daw"))

    def test_owner_and_id_matching_still_work(self):
        self.assertIn("a.daw.i", self.listed("rt-engineer"))
        self.assertIn("b.os.i", self.listed("b.os"))


if __name__ == "__main__":
    unittest.main()
