"""A locked worktree registered on Windows (gitdir C:/source/sound/...) held
feat/<item> on the Linux host: 25 launch_failed events on 2026-11-18, the
task waiting 300 s forever (wt_orphan.py)."""
import os
import shutil
import subprocess
import tempfile
import unittest
from types import SimpleNamespace

import support  # noqa: F401  (puts tools/ on sys.path)
from harness import launcher, wt_holder, wt_orphan


def git(*a, cwd):
    return subprocess.run(["git", "-C", cwd, *a], check=True,
                          capture_output=True, text=True).stdout


class FakeStore:
    def __init__(self):
        self.events, self.sets = [], []

    def active_runs(self):
        return []

    def event(self, tid, kind, detail):
        self.events.append((kind, detail))

    def set_task(self, tid, **kw):
        self.sets.append(kw)


class WindowsLeftover(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp(prefix="wt-orphan-")
        self.root = os.path.join(self.d, "root")
        git("init", "-q", "-b", "main", self.root, cwd=self.d)
        git("-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q",
            "--allow-empty", "-m", "base", cwd=self.root)
        held = os.path.join(self.d, "agent-w")
        git("worktree", "add", "-q", "-b", "feat/x", held, "main",
            cwd=self.root)
        git("worktree", "lock", "--reason", "claude agent agent-w (pid 20112)",
            held, cwd=self.root)
        # What the Windows checkout left: a gitdir no Linux path matches.
        admin = os.path.join(self.root, ".git", "worktrees", "agent-w")
        with open(os.path.join(admin, "gitdir"), "w") as f:
            f.write("C:/source/sound/.claude/worktrees/agent-w/.git\n")
        shutil.rmtree(held)

    def tearDown(self):
        shutil.rmtree(self.d, ignore_errors=True)

    def held_error(self):
        with self.assertRaises(wt_holder.BranchHeld) as cm:
            launcher.GitWorktrees(self.root).ensure("feature-x", "feat/x")
        return cm.exception

    def test_the_dead_locked_holder_is_released_and_the_launch_succeeds(self):
        e = self.held_error()
        self.assertEqual(wt_holder.kind_of(self.root, e.path),
                         wt_orphan.ORPHAN)
        o = SimpleNamespace(root=self.root, store=FakeStore(),
                            _block=lambda *a, **k: self.fail("blocked"))
        self.assertEqual(wt_holder.on_held(o, {"id": "feature-x"}, e, 100),
                         "freed")
        self.assertEqual(o.store.events[0][0], "worktree_freed")
        self.assertEqual(o.store.sets, [{"not_before": 100}])
        wt = launcher.GitWorktrees(self.root).ensure("feature-x", "feat/x")
        self.assertTrue(os.path.isdir(wt))
        self.assertIn("feat/x", git("branch", cwd=self.root))

    def test_a_locked_worktree_that_exists_still_waits(self):
        live = os.path.join(self.d, "live")
        git("worktree", "add", "-q", "-b", "feat/y", live, "main",
            cwd=self.root)
        git("worktree", "lock", live, cwd=self.root)
        self.assertEqual(wt_holder.kind_of(self.root, live), wt_holder.LOCKED)
        self.assertFalse(wt_orphan.missing(live))


if __name__ == "__main__":
    unittest.main()
