"""Locks hardening (owner, 2026-11-18): a run's worktree reached through a
symlink still matches the lock entry's real cwd, and a recycled pid no
longer keeps a dead lock entry alive."""
import os
import shutil
import tempfile
import unittest

import support  # noqa: F401  (puts tools/ on sys.path)
from harness import build_slot_probe, lock_probe, supervisor_sys


class SymlinkedWorktree(unittest.TestCase):
    """state.json records /home/.../worktrees/x (a symlink to /mnt/dados),
    build-slot.sh records cwd=$PWD, the real path: they must compare equal."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.real = os.path.join(self.tmp, "real")
        os.makedirs(os.path.join(self.real, "wt", "sub"))
        self.link = os.path.join(self.tmp, "link")
        try:
            os.symlink(self.real, self.link)
        except (OSError, NotImplementedError):
            self.skipTest("no symlinks on this host")

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    @unittest.skipIf(os.name == "nt", "posix paths")
    def test_under_sees_through_the_symlink(self):
        cwd = os.path.join(self.real, "wt", "sub")
        self.assertTrue(supervisor_sys.under(cwd, os.path.join(self.link, "wt")))
        self.assertTrue(supervisor_sys.under(os.path.join(self.link, "wt"),
                                             os.path.join(self.real, "wt")))
        self.assertFalse(supervisor_sys.under(os.path.join(self.real, "wtx"),
                                              os.path.join(self.link, "wt")))

    @unittest.skipIf(os.name == "nt", "posix paths")
    def test_holder_in_list_sees_through_the_symlink(self):
        listing = (f"holds pid=1 kind=linux user=a prio=2 start=1 "
                   f"cwd={self.real}/wt cmd=make \n")
        self.assertTrue(build_slot_probe.holder_in_list(
            listing, os.path.join(self.link, "wt")))

    def test_windows_forms_are_unchanged(self):
        self.assertEqual(supervisor_sys.posix("/c/Src/X/"), "c:/src/x")
        self.assertEqual(supervisor_sys.posix("C:\\Src\\X"), "c:/src/x")
        self.assertEqual(build_slot_probe._posix("/c/Src/X"), "c:/src/x")


class RecycledPid(unittest.TestCase):
    """kill -0 succeeds for any process with that number; one created after
    the entry was written is not the entry's writer."""

    def entry(self, **kw):
        e = {"kind": "linux", "pid": 4242, "start": 1000, "container": ""}
        e.update(kw)
        return e

    def alive(self, entry, created, containers=None):
        return lock_probe.entry_alive(
            entry, "linux", lambda pid: True,
            lambda name: (containers or {}).get(name, False), created)

    def test_a_pid_created_after_the_entry_is_dead(self):
        self.assertFalse(self.alive(self.entry(), lambda pid: 5000.0))

    def test_the_writer_itself_is_alive(self):
        self.assertTrue(self.alive(self.entry(), lambda pid: 999.5))

    def test_unknown_creation_time_stays_alive(self):
        self.assertTrue(self.alive(self.entry(), lambda pid: None))
        self.assertTrue(self.alive(self.entry(start=None), lambda pid: 5000.0))

    def test_a_recycled_pid_with_a_running_container_is_alive(self):
        e = self.entry(container="c1")
        self.assertTrue(self.alive(e, lambda pid: 5000.0, {"c1": True}))

    def test_without_created_the_old_behaviour_holds(self):
        self.assertTrue(lock_probe.entry_alive(
            self.entry(), "linux", lambda pid: True, lambda n: False))

    @unittest.skipIf(os.name == "nt", "linux /proc")
    def test_real_sys_reads_this_process_start_time(self):
        sysobj = supervisor_sys.RealSys(lock=tempfile.gettempdir())
        e = self.entry(pid=os.getpid(), start=1)
        self.assertFalse(sysobj.entry_alive(e))
        e["start"] = int(supervisor_sys.process_created(os.getpid())) + 5
        self.assertTrue(sysobj.entry_alive(e))


if __name__ == "__main__":
    unittest.main()
