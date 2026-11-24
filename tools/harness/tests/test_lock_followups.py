"""A reaper never removes a slot that changed owner since its probe, and the
Windows process-time call declares HANDLE types (harness BACKLOG follow-ups).
(lock_probe.entry_alive already compares the start token: test_lock_hardening.)"""
import ctypes
import os
import shutil
import tempfile
import types
import unittest
from ctypes import wintypes

import support  # noqa: F401  (puts tools/ on sys.path)
from harness import supervisor_sys


class LockRemoveRechecks(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.sys = supervisor_sys.RealSys(lock=self.tmp)
        os.makedirs(os.path.join(self.tmp, "wait"))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def write(self, path, **kv):
        with open(path, "w") as f:
            f.write("".join(f"{k}={v}\n" for k, v in kv.items()))

    def slot(self, **kv):
        d = os.path.join(self.tmp, "slot-0")
        os.makedirs(d, exist_ok=True)
        self.write(os.path.join(d, "owner"), **kv)
        return d

    def test_an_unchanged_slot_is_removed(self):
        d = self.slot(pid=5, kind="linux", start=100)
        (e,) = self.sys.lock_entries()
        self.assertTrue(self.sys.lock_remove(e))
        self.assertFalse(os.path.exists(d))

    def test_a_slot_that_changed_owner_is_kept(self):
        d = self.slot(pid=5, kind="linux", start=100)
        (e,) = self.sys.lock_entries()
        self.slot(pid=9, kind="linux", start=200)   # claimed since the probe
        self.assertFalse(self.sys.lock_remove(e))
        self.assertTrue(os.path.isdir(d))

    def test_the_same_pid_with_a_new_start_is_another_holder(self):
        d = self.slot(pid=5, kind="linux", start=100)
        (e,) = self.sys.lock_entries()
        self.slot(pid=5, kind="linux", start=300)
        self.assertFalse(self.sys.lock_remove(e))
        self.assertTrue(os.path.isdir(d))

    def test_a_claim_that_got_its_owner_file_is_kept(self):
        d = os.path.join(self.tmp, "slot-0")
        os.makedirs(d)
        (e,) = self.sys.lock_entries()
        self.assertTrue(e["claiming"])
        self.slot(pid=9, kind="linux", start=200)
        self.assertFalse(self.sys.lock_remove(e))
        self.assertTrue(os.path.isdir(d))

    def test_a_ticket_rewritten_since_is_kept(self):
        t = os.path.join(self.tmp, "wait", "t1")
        self.write(t, pid=5, kind="linux", start=100)
        (e,) = self.sys.lock_entries()
        self.write(t, pid=6, kind="linux", start=400)
        self.assertFalse(self.sys.lock_remove(e))
        self.assertTrue(os.path.exists(t))

    def test_a_ticket_unchanged_is_removed(self):
        t = os.path.join(self.tmp, "wait", "t1")
        self.write(t, pid=5, kind="linux", start=100)
        (e,) = self.sys.lock_entries()
        self.assertTrue(self.sys.lock_remove(e))
        self.assertFalse(os.path.exists(t))


class Kernel32Types(unittest.TestCase):
    def fake(self):
        names = ("OpenProcess", "GetExitCodeProcess", "GetProcessTimes",
                 "CloseHandle")
        return types.SimpleNamespace(
            **{n: types.SimpleNamespace() for n in names})

    def test_handle_calls_declare_handle_types(self):
        k32 = self.fake()
        supervisor_sys.declare_k32(k32, wintypes, ctypes.c_void_p)
        self.assertIs(k32.OpenProcess.restype, wintypes.HANDLE)
        self.assertEqual(k32.OpenProcess.argtypes,
                         [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD])
        for name in ("GetExitCodeProcess", "GetProcessTimes", "CloseHandle"):
            fn = getattr(k32, name)
            self.assertIs(fn.argtypes[0], wintypes.HANDLE, name)
            self.assertIs(fn.restype, wintypes.BOOL, name)
        self.assertEqual(len(k32.GetProcessTimes.argtypes), 5)


if __name__ == "__main__":
    unittest.main()
