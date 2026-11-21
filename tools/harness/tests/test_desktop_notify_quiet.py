"""harness/supervisor_sys.desktop_notify: a test run never raises a real
desktop toast (a simulated low disk once sent the owner ~200 alerts)."""
import unittest
from unittest import mock

import support  # noqa: F401  (puts the harness package on sys.path)
from harness import supervisor_sys


class DesktopNotifyQuiet(unittest.TestCase):
    def test_no_process_is_started_under_unittest(self):
        with mock.patch.object(supervisor_sys.subprocess, "run") as run:
            supervisor_sys.desktop_notify("title", "text")
        run.assert_not_called()


if __name__ == "__main__":
    unittest.main()
