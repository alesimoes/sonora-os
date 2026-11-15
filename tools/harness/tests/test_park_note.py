"""Which parked remainder notes name software still to build (2026-11-14)."""
import unittest

import support  # noqa: F401  (path setup)
from harness import park_note


class SoftwareParts(unittest.TestCase):
    def test_ui_work_beside_a_hardware_run_is_software(self):
        note = ("Still open: aux/Master inserts (PluginHosting keyed by "
                "strip, per bus), hardware output check on the UMC1820")
        self.assertEqual(park_note.software_parts(note), [
            "aux/Master inserts (PluginHosting keyed by strip, per bus)"])

    def test_only_hardware_listed_is_no_software(self):
        self.assertEqual(park_note.software_parts(
            "Open parts: latency run on the UMC1820; bare-metal boot test"),
            [])

    def test_a_note_without_an_open_list_names_no_software(self):
        self.assertEqual(park_note.software_parts(
            "Only the UMC1820 run is left; all code is on main (PR #753)."),
            [])
        self.assertEqual(park_note.software_parts(None), [])

    def test_the_list_ends_at_the_sentence(self):
        self.assertEqual(park_note.open_parts(
            "Left: none. The code merged as #12, see the PR."), [])
        self.assertEqual(park_note.open_parts(
            "Remaining: meter ballistics; KVM boot. Everything else merged."),
            ["meter ballistics", "KVM boot"])


if __name__ == "__main__":
    unittest.main()
