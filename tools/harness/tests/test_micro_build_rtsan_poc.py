"""The PR gate leaves out label "poc" in the RTSan stage as it does in the
Build+test stage (PR #1311: four poc guitar tests failed their accuracy checks
under RTSan, with no RealtimeSanitizer report, and failed the PR)."""
import os
import re
import shutil
import stat
import subprocess
import tempfile
import unittest

TOOLS = os.path.join(os.path.dirname(__file__), "..", "..")
STUB = """#!/bin/bash
# Lists poc_t only when -LE ^poc$ is absent; runs print their regex.
excl=0; list=0
for a in "$@"; do [[ "$a" == '^poc$' ]] && excl=1; [[ "$a" == -N ]] && list=1; done
if ((list)); then echo "  Test  #1: ok_t"; ((excl)) || echo "  Test  #2: poc_t"; exit 0; fi
echo "RAN $*"; echo "100% tests passed, 0 tests failed out of 1"
"""


class RtsanPoc(unittest.TestCase):
    def test_micro_build_passes_the_poc_exclusion(self):
        text = open(os.path.join(TOOLS, "micro-build.sh"), encoding="utf-8").read()
        self.assertRegex(text, r"args=\(-LE '\^poc\$'\)\n\s+if \[\[ \"\$scope\" != all")
        self.assertIn("build-rtsan.sh\" \"${args[@]}\"", text)

    def test_ctest_names_does_not_owe_an_excluded_test(self):
        bash = shutil.which("bash")
        if not bash:
            self.skipTest("no bash")
        with tempfile.TemporaryDirectory() as d:
            ctest = os.path.join(d, "ctest")
            with open(ctest, "w") as f:
                f.write(STUB)
            os.chmod(ctest, os.stat(ctest).st_mode | stat.S_IXUSR)
            names = os.path.join(d, "names")
            with open(names, "w") as f:
                f.write("ok_t\npoc_t\n")
            script = (f'. "{TOOLS}/lib/ctest-names.sh"; '
                      f'ctest_names b "{names}" "{d}/log" -LE "^poc$"; '
                      'echo "known=$CTEST_NAMES_KNOWN"')
            r = subprocess.run([bash, "-c", script], capture_output=True, text=True,
                               env=dict(os.environ, PATH=d + os.pathsep + os.environ["PATH"]))
        self.assertIn("known=1", r.stdout, r.stdout + r.stderr)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)


if __name__ == "__main__":
    unittest.main()
