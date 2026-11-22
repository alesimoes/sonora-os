"""Every top-level directory the root CMakeLists.txt adds as a module must
reach the micro build gate: a path table that forgets one makes PRs touching
it pass with "nothing to build" (assistant/, PR #1168). This protects the
gate: a new module without a case in micro-build.sh and ci-micro-label.sh
fails here."""
import os
import re
import shutil
import subprocess
import tempfile
import unittest

import support  # noqa: F401  (sets sys.path)

ROOT = os.path.abspath(os.path.join(support.TOOLS, ".."))


def module_dirs():
    with open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8") as f:
        text = f.read()
    tops = {m.group(1).split("/")[0]
            for m in re.finditer(r"^\s*add_subdirectory\(\s*([^)\s]+)", text, re.M)}
    tops.discard("")
    return sorted(tops)


def micro_dry_run(path):
    with tempfile.NamedTemporaryFile("w", suffix=".files", delete=False) as f:
        f.write(path + "\n")
    try:
        return subprocess.run(["bash", os.path.join(ROOT, "tools", "micro-build.sh"),
                               "--dry-run", "--files-from", f.name],
                              cwd=ROOT, capture_output=True, text=True).stdout
    finally:
        os.unlink(f.name)


def label(mode, path):
    return subprocess.run(["bash", "ci-micro-label.sh", mode], cwd=support.TOOLS,
                          input=path + "\n", capture_output=True, text=True).stdout


@unittest.skipUnless(shutil.which("bash"), "needs bash")
class ModulesReachTheGate(unittest.TestCase):
    def test_modules_were_found(self):
        mods = module_dirs()
        self.assertIn("assistant", mods)
        self.assertIn("engine", mods)

    def test_every_module_is_built_by_micro_build(self):
        for d in module_dirs():
            with self.subTest(module=d):
                self.assertNotIn("nothing to build", micro_dry_run(d + "/some/file.cpp"))

    def test_every_module_names_a_ci_job(self):
        for d in module_dirs():
            with self.subTest(module=d):
                self.assertNotIn("Nothing to build", label("build", d + "/some/file.cpp"))

    def test_assistant_is_off_the_real_time_path(self):
        self.assertIn("no real-time code", label("rtsan", "assistant/src/x.cpp"))
        self.assertIn("rtsan=0", micro_dry_run("assistant/src/x.cpp"))


if __name__ == "__main__":
    unittest.main()
