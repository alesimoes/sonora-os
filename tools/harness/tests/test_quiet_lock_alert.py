"""Heavy-lock alerts stay in the console, never a desktop toast (owner
2026-11-18), the same as stalls; other alerts still toast."""
import unittest

import support  # noqa: F401  (puts tools/ on sys.path)
from harness.supervisor import Alerts, Thresholds


class QuietLock(unittest.TestCase):
    def alerts(self):
        self.toasts = []
        return Alerts(lambda: 1.0e9, Thresholds(notify=True),
                      lambda title, text: self.toasts.append(title))

    def test_lock_alert_is_listed_but_not_toasted(self):
        a = self.alerts()
        a.raise_("lock:engineer", "engineer holds the heavy lock for 40 min",
                 check="lock")
        a.raise_("stall:x", "stalled", check="stall")
        self.assertEqual(self.toasts, [])
        self.assertEqual(sorted(a.cur), ["lock:engineer", "stall:x"])
        self.assertEqual(a.cur["lock:engineer"].row()["check"], "lock")

    def test_other_alerts_still_toast(self):
        a = self.alerts()
        a.raise_("disk:low", "10 GB free", check="disk")
        self.assertEqual(self.toasts, ["SonoraOS harness: disk"])


if __name__ == "__main__":
    unittest.main()
