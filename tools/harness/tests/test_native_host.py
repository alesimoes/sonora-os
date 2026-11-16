"""A native Linux host without Docker (owner's Ubuntu machine, 2026-11-16):
the build mode is chosen per host, the Docker guard holds nothing there and
never probes Docker, and the launcher finds the claude CLI outside PATH."""
import os
import unittest

import support
from harness import build_mode as B, claude_bin as C, docker_guard as D
from harness import launcher
from harness.store import Store


def which_of(*found):
    return lambda name: f"/usr/bin/{name}" if name in found else None


class BuildMode(unittest.TestCase):
    def test_forced_mode_wins(self):
        self.assertEqual(B.build_mode({"SONORA_BUILD_MODE": "native"},
                                      "win32", which_of("docker")), "native")
        self.assertEqual(B.build_mode({"SONORA_BUILD_MODE": "Docker"},
                                      "linux", which_of()), "docker")

    def test_windows_and_github_stay_on_docker(self):
        self.assertEqual(B.build_mode({}, "win32", which_of()), "docker")
        self.assertEqual(B.build_mode({"GITHUB_ACTIONS": "true"}, "linux",
                                      which_of()), "docker")

    def test_linux_follows_the_docker_cli(self):
        self.assertEqual(B.build_mode({}, "linux", which_of()), "native")
        self.assertEqual(B.build_mode({"SONORA_BUILD_MODE": "auto"}, "linux",
                                      which_of("docker")), "docker")


class NativeGuard(unittest.TestCase):
    def setUp(self):
        self.tmp = support.tempfile.mkdtemp(prefix="nh-")
        self.addCleanup(support.shutil.rmtree, self.tmp, True)
        self.store = Store(os.path.join(self.tmp, "state.json"))
        self.addCleanup(self.store.close)

    def test_native_holds_no_pool_and_reports_its_mode(self):
        g = D.for_host(self.store, mode="native")
        for now in (0.0, 61.0, 3600.0):
            self.assertEqual(g.held(now), frozenset())
        pools = {"build": {}, "qa": {}}
        st = g.status(pools)
        self.assertEqual(st["build_mode"], "native")
        self.assertEqual(st["docker_held"], [])
        self.assertFalse(pools["build"]["docker_down"])
        self.assertFalse(any(e["kind"] == "docker_down"
                             for e in self.store.events("daemon", limit=20)))

    def test_docker_mode_keeps_the_real_probe(self):
        g = D.for_host(self.store, mode="docker")
        self.assertIs(g.probe, D.docker_up)
        self.assertEqual(g.status()["build_mode"], "docker")


class ClaudeBin(unittest.TestCase):
    def test_env_names_it(self):
        self.assertEqual(C.resolve({"SONORA_CLAUDE": "/opt/c"}, which_of()),
                         "/opt/c")

    def test_on_path_stays_bare(self):
        self.assertEqual(C.resolve({}, which_of("claude")), "claude")

    def test_user_service_path_falls_back_to_local_bin(self):
        want = os.path.expanduser("~/.local/bin/claude")
        got = C.resolve({}, which_of(), exists=lambda p: p == want)
        self.assertEqual(got, want)

    def test_launcher_uses_it(self):
        self.assertEqual(launcher.claude_argv(None, which="/x/claude"),
                         ["/x/claude"])


if __name__ == "__main__":
    unittest.main()
