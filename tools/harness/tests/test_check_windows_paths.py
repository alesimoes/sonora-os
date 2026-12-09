"""tools/check_windows_paths.py: the paths a Windows checkout refuses
(aux.add.schema.json stopped every Windows nightly job, run 48076319013)."""
import os
import subprocess
import sys
import unittest

TOOLS = os.path.join(os.path.dirname(__file__), "..", "..")
sys.path.insert(0, TOOLS)
import check_windows_paths as cwp  # noqa: E402


class WindowsPaths(unittest.TestCase):
    def test_device_names_before_the_first_dot(self):
        for p in ("docs/protocol/ssp/v1/aux.add.schema.json", "a/CON", "a/nul.txt",
                  "Com1.json", "lpt9/x", "prn.a.b"):
            self.assertIsNotNone(cwp.path_problem(p), p)

    def test_names_that_only_look_alike_pass(self):
        for p in ("docs/protocol/ssp/v1/_aux.add.schema.json", "auxiliary.h",
                  "a/console.cpp", "com10.txt", "com0.txt", "lpt.txt", "x/aux_send.cpp",
                  "send.add.schema.json"):
            self.assertIsNone(cwp.path_problem(p), p)

    def test_trailing_dot_space_and_illegal_characters(self):
        for p in ("a/b.", "a/b ", "a/b:c", 'a/"q"', "a/b?.txt", "a/b|c"):
            self.assertIsNotNone(cwp.path_problem(p), p)

    def test_cli_lists_and_fails(self):
        r = subprocess.run([sys.executable, os.path.join(TOOLS, "check_windows_paths.py")],
                           input="ok/file.txt\nx/aux.add.json\n", capture_output=True,
                           text=True, check=False)
        self.assertEqual(r.returncode, 1)
        self.assertIn("x/aux.add.json", r.stdout)
        self.assertNotIn("ok/file.txt", r.stdout)

    def test_the_tree_has_none(self):
        root = os.path.abspath(os.path.join(TOOLS, ".."))
        try:
            files = subprocess.run(["git", "-C", root, "ls-files"], capture_output=True,
                                   text=True, check=True).stdout.splitlines()
        except (OSError, subprocess.CalledProcessError):
            self.skipTest("no git checkout")
        bad = [f for f in files if cwp.path_problem(f)]
        self.assertEqual(bad, [])


if __name__ == "__main__":
    unittest.main()
