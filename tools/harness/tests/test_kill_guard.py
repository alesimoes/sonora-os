"""kill_tree never signals init or the daemon's own process group
(2026-11-08: a fake run with pid=1 made the supervisor killpg the CI
runner; the Harness job hung 20 minutes three times with no log)."""
import os
import subprocess
import sys
import textwrap
import unittest
from unittest import mock

import support  # sets sys.path
from harness import launcher, proctree


class KillGuard(unittest.TestCase):
    def test_init_and_self_are_never_signalled(self):
        for kill in (launcher.kill_tree, proctree.kill_tree):
            with mock.patch("os.kill") as k, \
                    mock.patch("subprocess.run") as run:
                if hasattr(os, "killpg"):
                    with mock.patch("os.killpg") as kpg:
                        for pid in (0, 1, os.getpid()):
                            kill(pid)
                        kpg.assert_not_called()
                else:
                    for pid in (0, 1, os.getpid()):
                        kill(pid)
                k.assert_not_called()
                run.assert_not_called()

    @unittest.skipIf(os.name == "nt", "process groups are POSIX")
    def test_a_child_in_our_group_is_killed_alone(self):
        with mock.patch("os.getpgid", return_value=os.getpgrp()), \
                mock.patch("os.killpg") as kpg, mock.patch("os.kill") as k:
            launcher.kill_tree(424242)
            proctree.kill_tree(424242)
        kpg.assert_not_called()
        self.assertEqual(k.call_count, 2)

    @unittest.skipUnless(sys.platform.startswith("linux"),
                         "thread ids share the pid space on Linux only")
    def test_a_thread_of_ours_is_never_signalled(self):
        """kill(2) on a thread id signals the thread's whole process, and
        getpgid() answers for it, so a stale or made-up pid that is now one
        of our own threads killed the caller (2026-11-17, PR #946: a test
        run with pid=7000 SIGKILLed the Harness job's unittest process).
        A child process makes the call: a regression kills it, not the
        suite."""
        code = textwrap.dedent("""
            import sys, threading
            sys.path.insert(0, sys.argv[1])
            from harness import launcher, proctree
            tid, stop = [], threading.Event()
            t = threading.Thread(target=lambda: (
                tid.append(threading.get_native_id()), stop.wait()))
            t.start()
            while not tid:
                pass
            proctree.kill_tree(tid[0])
            launcher.kill_tree(tid[0])
            stop.set()
            t.join()
            print("alive")
        """)
        r = subprocess.run([sys.executable, "-c", code, support.TOOLS],
                           capture_output=True, text=True, timeout=60)
        self.assertEqual((r.returncode, r.stdout.strip()), (0, "alive"),
                         r.stderr[-500:])


if __name__ == "__main__":
    unittest.main()
