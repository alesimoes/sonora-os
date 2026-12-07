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


# Top-level directories that are not a module themselves: tools/ holds the
# scripts and the harness (no build), and only the subdirectory the root
# adds (tools/agent) is a module. Reducing tools/agent to "tools" made the
# test probe tools/some/file.cpp, which rightly builds nothing.
SCRIPT_TOPS = ("tools",)


def module_of(subdir):
    top = subdir.split("/")[0]
    return subdir if top in SCRIPT_TOPS else top


def module_dirs(root=ROOT):
    with open(os.path.join(root, "CMakeLists.txt"), encoding="utf-8") as f:
        text = f.read()
    mods = {module_of(m.group(1).rstrip("/"))
            for m in re.finditer(r"^\s*add_subdirectory\(\s*([^)\s]+)", text, re.M)}
    mods.discard("")
    return sorted(mods)


# Modules added by open branches before their root add_subdirectory lands on
# main, mapped ahead so their first PR does not pass the gate with "nothing
# to build". Empty: tools/agent landed (2026-11-24).
PENDING_MODULES = ()


def walked_cmake_dirs(root=ROOT):
    """Every directory holding a CMakeLists.txt below `root`, repo-relative."""
    found = set()
    for base, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs
                         if not d.startswith((".", "build")) and d not in ("third_party", "node_modules"))
        if "CMakeLists.txt" in files and base != root:
            found.add(os.path.relpath(base, root).replace(os.sep, "/"))
    return found


def root_subdirectories(root=ROOT):
    """The paths the root CMakeLists.txt passes to add_subdirectory()."""
    with open(os.path.join(root, "CMakeLists.txt"), encoding="utf-8") as f:
        text = f.read()
    return {m.group(1).rstrip("/")
            for m in re.finditer(r"^\s*add_subdirectory\(\s*([^)\s]+)", text, re.M)}


def stale_pending(root=ROOT, pending=PENDING_MODULES):
    """Pending entries the tree already has: each must be deleted, or the
    list grows entries nobody checks any more."""
    known = walked_cmake_dirs(root) | root_subdirectories(root)
    return sorted(p for p in pending if p in known)


def cmake_dirs():
    """The walked directories plus the pending modules: each one owns
    targets a PR can change."""
    return sorted(walked_cmake_dirs() | set(PENDING_MODULES))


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

    def test_no_pending_module_is_already_in_the_tree(self):
        stale = stale_pending()
        self.assertEqual(stale, [], "delete %s from PENDING_MODULES in "
                         "test_micro_module_coverage.py: the tree has it now" % stale)

    def test_agent_tools_are_off_the_real_time_path(self):
        self.assertIn("no real-time code", label("rtsan", "tools/agent/server.cpp"))
        self.assertIn("rtsan=0", micro_dry_run("tools/agent/server.cpp"))
        self.assertIn("Build + test: agent", label("build", "tools/agent/server.cpp"))

    def test_assistant_is_off_the_real_time_path(self):
        self.assertIn("no real-time code", label("rtsan", "assistant/src/x.cpp"))
        self.assertIn("rtsan=0", micro_dry_run("assistant/src/x.cpp"))


class StalePendingCheck(unittest.TestCase):
    """stale_pending against a throwaway tree, never the repository."""

    def tree(self, cmake_text, dirs=()):
        root = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, root)
        with open(os.path.join(root, "CMakeLists.txt"), "w", encoding="utf-8") as f:
            f.write(cmake_text)
        for d in dirs:
            os.makedirs(os.path.join(root, d))
            open(os.path.join(root, d, "CMakeLists.txt"), "w").close()
        return root

    def test_an_entry_added_by_the_root_is_stale(self):
        root = self.tree("add_subdirectory(tools/fake_mod)\n")
        self.assertEqual(stale_pending(root, ("tools/fake_mod",)), ["tools/fake_mod"])

    def test_an_entry_found_by_the_walk_is_stale(self):
        root = self.tree("", ["tools/fake_mod"])
        self.assertEqual(stale_pending(root, ("tools/fake_mod", "tools/other")),
                         ["tools/fake_mod"])

    def test_a_scripts_top_keeps_its_module_path(self):
        root = self.tree("add_subdirectory(tools/agent)\nadd_subdirectory(engine/core)\n")
        self.assertEqual(module_dirs(root), ["engine", "tools/agent"])

    def test_an_entry_absent_from_the_tree_is_still_pending(self):
        root = self.tree("add_subdirectory(engine/core)\n", ["engine/core"])
        self.assertEqual(stale_pending(root, ("tools/fake_mod",)), [])

    def test_the_walk_finds_nested_directories(self):
        root = self.tree("", ["a/b", "build-x/c", ".hidden/d"])
        self.assertEqual(walked_cmake_dirs(root), {"a/b"})


if __name__ == "__main__":
    unittest.main()
