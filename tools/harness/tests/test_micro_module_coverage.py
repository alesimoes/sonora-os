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


# Modules added by open branches before their root add_subdirectory lands on
# main: tools/agent (sonora-agent-tools, ADR-0337) is built unconditionally
# by add_subdirectory(tools/agent) on agent-proto/*. Mapping it ahead keeps
# its first PR from passing the gate with "nothing to build".
PENDING_MODULES = ("tools/agent",)


def cmake_dirs():
    """Every directory holding a CMakeLists.txt below the root, plus the
    pending modules: each one owns targets a PR can change."""
    found = set(PENDING_MODULES)
    for base, dirs, files in os.walk(ROOT):
        dirs[:] = [d for d in dirs
                   if not d.startswith((".", "build")) and d not in ("third_party", "node_modules")]
        if "CMakeLists.txt" in files and base != ROOT:
            found.add(os.path.relpath(base, ROOT).replace(os.sep, "/"))
    return sorted(found)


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

    def test_every_cmake_directory_is_built_by_micro_build(self):
        for d in cmake_dirs():
            with self.subTest(directory=d):
                self.assertNotIn("nothing to build", micro_dry_run(d + "/some/file.cpp"))

    def test_every_cmake_directory_names_a_ci_job(self):
        for d in cmake_dirs():
            with self.subTest(directory=d):
                self.assertNotIn("Nothing to build", label("build", d + "/some/file.cpp"))

    def test_agent_tools_are_off_the_real_time_path(self):
        self.assertIn("no real-time code", label("rtsan", "tools/agent/server.cpp"))
        self.assertIn("rtsan=0", micro_dry_run("tools/agent/server.cpp"))
        self.assertIn("Build + test: agent", label("build", "tools/agent/server.cpp"))

    def test_assistant_is_off_the_real_time_path(self):
        self.assertIn("no real-time code", label("rtsan", "assistant/src/x.cpp"))
        self.assertIn("rtsan=0", micro_dry_run("assistant/src/x.cpp"))


if __name__ == "__main__":
    unittest.main()
