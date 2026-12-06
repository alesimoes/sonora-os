"""A branch held by a stale worktree (2026-11-14, PR #769: every integrator
launch of feat/time.varispeed failed for ~8 h with "already used by
worktree at .../tv-int"; three relaunches, escalated, hourly alerts only)."""
import os
import shutil
import subprocess
import tempfile
import unittest

import support
from harness import launcher, wt_holder
from harness.supervisor import Supervisor, Thresholds
from test_supervisor import NOW, FakeSys

STDERR = ("Preparing worktree (checking out 'feat/time.varispeed')\n"
          "fatal: 'feat/time.varispeed' is already used by worktree at "
          "'C:/source/sound/.claude/worktrees/tv-int'")


def git(*a, cwd):
    return subprocess.run(["git", "-C", cwd, *a], check=True,
                          capture_output=True, text=True).stdout


class Parse(unittest.TestCase):
    def test_the_holder_is_read_from_both_git_wordings(self):
        self.assertEqual(wt_holder.holder_of(STDERR), (
            "feat/time.varispeed", "C:/source/sound/.claude/worktrees/tv-int"))
        self.assertEqual(wt_holder.holder_of(
            "fatal: 'b' is already checked out at '/x/y'"), ("b", "/x/y"))
        self.assertIsNone(wt_holder.holder_of("fatal: invalid reference: b"))


class RealGit(unittest.TestCase):
    """The holder checks and the removal on a real repository with an
    origin, the way the daemon's checkout sees it."""

    def setUp(self):
        self.d = tempfile.mkdtemp(prefix="wt-held-")
        self.origin = os.path.join(self.d, "origin.git")
        self.root = os.path.join(self.d, "root")
        git("init", "-q", "--bare", self.origin, cwd=self.d)
        git("init", "-q", "-b", "main", self.root, cwd=self.d)
        self.commit(self.root, "base")
        git("remote", "add", "origin", self.origin, cwd=self.root)
        git("push", "-q", "origin", "main", cwd=self.root)
        git("fetch", "-q", "origin", cwd=self.root)
        self.held = os.path.join(self.d, "tv-int")
        git("worktree", "add", "-q", "-b", "feat/x", self.held, "main",
            cwd=self.root)
        self.commit(self.held, "work")
        git("push", "-q", "origin", "feat/x", cwd=self.held)

    def tearDown(self):
        shutil.rmtree(self.d, ignore_errors=True)

    def commit(self, cwd, msg):
        git("-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q",
            "--allow-empty", "-m", msg, cwd=cwd)

    def ensure(self):
        return launcher.GitWorktrees(self.root).ensure("feature-x", "feat/x")

    def held_error(self):
        with self.assertRaises(wt_holder.BranchHeld) as cm:
            self.ensure()
        self.assertTrue(wt_holder.same_path(cm.exception.path, self.held))
        self.assertEqual(cm.exception.branch, "feat/x")
        return cm.exception

    def test_a_clean_pushed_holder_is_removed_and_the_launch_succeeds(self):
        e = self.held_error()
        self.assertIsNone(wt_holder.why_kept(e.path, e.branch,
                                             lambda p: False))
        self.assertEqual(wt_holder.remove(self.root, e.path), (True, ""))
        self.assertTrue(os.path.isdir(self.ensure()))

    def test_uncommitted_work_keeps_the_holder(self):
        with open(os.path.join(self.held, "x.txt"), "w") as f:
            f.write("unsaved")
        e = self.held_error()
        self.assertIn("uncommitted",
                      wt_holder.why_kept(e.path, e.branch, lambda p: False))

    def test_unpushed_commits_keep_the_holder(self):
        self.commit(self.held, "not pushed")
        e = self.held_error()
        self.assertIn("not on origin",
                      wt_holder.why_kept(e.path, e.branch, lambda p: False))

    def test_a_live_run_keeps_the_holder(self):
        e = self.held_error()
        self.assertEqual(wt_holder.why_kept(e.path, e.branch, lambda p: True),
                         wt_holder.IN_USE)

    def test_the_main_checkout_and_a_locked_worktree_are_told_apart(self):
        """A live Claude Code agent's worktree is locked; the main checkout
        is the owner's. Neither is ever a removal candidate."""
        self.assertIsNone(wt_holder.kind_of(self.root, self.held))
        self.assertEqual(wt_holder.kind_of(self.root, self.root),
                         wt_holder.MAIN)
        git("worktree", "lock", "--reason", "claude agent agent-1",
            self.held, cwd=self.root)
        self.assertEqual(wt_holder.kind_of(self.root, self.held),
                         wt_holder.LOCKED)

    def test_a_hung_git_times_out(self):
        r = wt_holder.run_git(["-c", "alias.hang=!sleep 30", "hang"],
                              self.root, timeout=1)
        self.assertEqual(r.returncode, 124)
        self.assertTrue(r.stderr.startswith(wt_holder.TIMED_OUT))

    @unittest.skipUnless(os.path.isdir("/proc"), "reads /proc")
    def test_a_hung_git_leaves_no_child_behind(self):
        pidfile = os.path.join(self.root, "hang.pid")
        r = wt_holder.run_git(
            ["-c", "alias.hang=!echo $$ > '%s'; exec sleep 30" % pidfile, "hang"],
            self.root, timeout=1)
        self.assertEqual(r.returncode, 124)
        with open(pidfile) as f:
            pid = int(f.read())
        # run_git returned once the pipes closed, so the shell is exiting
        # (its descriptors already released, which no live `sleep 30`
        # does), a zombie, or gone: no wait needed.
        try:
            fds = os.listdir("/proc/%d/fd" % pid)
        except OSError:
            fds = []   # gone, or past the point where /proc shows its files
        self.assertEqual(fds, [])


class HeldWorktrees(support.DirWorktrees):
    def __init__(self, root, path):
        super().__init__(root)
        self.held = path

    def ensure(self, task_id, branch, base=None):
        if self.held:
            raise wt_holder.BranchHeld(branch, self.held, STDERR)
        return super().ensure(task_id, branch, base)


class Daemon(support.DaemonCase):
    """The launch path: a held branch never spends an attempt."""

    def held(self, why):
        o = self.make(floors={"daw": 1})
        path = os.path.join(self.tmp, "tv-int")
        o.worktrees = HeldWorktrees(self.tmp, path)
        removed = []

        def fake_git(args, cwd):
            if args[:2] == ["worktree", "remove"]:
                removed.append(args[2])
                o.worktrees.held = None
            out = "  origin/feat/x\n" if args[0] == "branch" else ""
            if args[0] == "status" and why == "dirty":
                out = " M a.cpp\n"
            return subprocess.CompletedProcess(args, 0, out, "")
        o.store.add_task("t1", "daw", "rt-engineer", files=["engine/x/**"])
        t = o.store.get_task("t1")
        e = wt_holder.BranchHeld("feat/time.varispeed", path, STDERR)
        return o, wt_holder.on_held(o, t, e, o.clock(), fake_git), removed

    def test_clean_holder_is_freed_without_spending_an_attempt(self):
        o, what, removed = self.held("clean")
        self.assertEqual(what, "freed")
        self.assertEqual(len(removed), 1)
        t = o.store.get_task("t1")
        self.assertEqual((t["state"], t["attempts"]), ("queued", 0))
        kinds = [e["kind"] for e in o.store.events("t1")]
        self.assertIn("worktree_freed", kinds)

    def test_dirty_holder_blocks_with_the_path_and_conflict(self):
        o, what, removed = self.held("dirty")
        self.assertEqual((what, removed), ("blocked", []))
        t = o.store.get_task("t1")
        self.assertEqual((t["state"], t["cause"]), ("blocked", "conflict"))
        self.assertIn(os.path.join(self.tmp, "tv-int"), t["note"])
        self.assertIn("uncommitted", t["note"])

    def test_live_run_in_the_holder_waits(self):
        o = self.make(floors={"daw": 1})
        path = os.path.join(self.tmp, "tv-int")
        o.store.add_task("t1", "daw", "rt-engineer")
        o.store.add_task("t0", "daw", "rt-engineer")
        o.store.add_run(id="t0-r1", task_id="t0", role="integrator",
                        name="int-1", state="integrating",
                        pid=support.NO_SUCH_PID,
                        started=o.clock(), last_beat=o.clock(),
                        result_path="r", stream_path="s",
                        worktree=path.replace("\\", "/"))
        e = wt_holder.BranchHeld("feat/x", path, STDERR)
        what = wt_holder.on_held(o, o.store.get_task("t1"), e, o.clock(),
                                 lambda a, c: self.fail("no git while busy"))
        self.assertEqual(what, "waiting")
        t = o.store.get_task("t1")
        self.assertEqual((t["state"], t["attempts"]), ("queued", 0))
        self.assertGreater(t["not_before"], o.clock())

    def listed(self, kind):
        """on_held with `git worktree list` naming the holder as kind."""
        o = self.make(floors={"daw": 1})
        path = os.path.join(self.tmp, "tv-int").replace("\\", "/")
        os.makedirs(path, exist_ok=True)    # a live agent's checkout exists
        main = path if kind == "main" else self.tmp.replace("\\", "/")
        lock = "locked claude agent\n" if kind == "locked" else ""
        listing = (f"worktree {main}\nHEAD 1\nbranch refs/heads/main\n\n" +
                   ("" if kind == "main" else
                    f"worktree {path}\nHEAD 2\nbranch refs/heads/feat/x\n"
                    f"{lock}\n"))
        calls = []

        def fake_git(args, cwd):
            calls.append(args[:2])
            if args[:2] == ["worktree", "list"]:
                if kind == "timeout":
                    return subprocess.CompletedProcess(
                        args, 124, "", wt_holder.TIMED_OUT + " after 1 s")
                return subprocess.CompletedProcess(args, 0, listing, "")
            return subprocess.CompletedProcess(args, 0, "  origin/feat/x\n"
                                               if args[0] == "branch" else "",
                                               "")
        o.store.add_task("t1", "daw", "rt-engineer", files=["engine/x/**"])
        e = wt_holder.BranchHeld("feat/x", path, STDERR)
        what = wt_holder.on_held(o, o.store.get_task("t1"), e, o.clock(),
                                 fake_git)
        self.assertNotIn(["worktree", "remove"], calls)
        return o, what

    def test_a_locked_agent_worktree_waits_and_is_never_removed(self):
        o, what = self.listed("locked")
        self.assertEqual(what, "waiting")
        t = o.store.get_task("t1")
        self.assertEqual((t["state"], t["attempts"]), ("queued", 0))
        self.assertGreater(t["not_before"], o.clock())

    def test_a_timed_out_git_waits(self):
        o, what = self.listed("timeout")
        self.assertEqual(what, "waiting")
        self.assertEqual(o.store.get_task("t1")["state"], "queued")

    def test_the_main_checkout_is_blocked_without_a_removal_hint(self):
        o, what = self.listed("main")
        self.assertEqual(what, "blocked")
        t = o.store.get_task("t1")
        self.assertEqual((t["state"], t["cause"]), ("blocked", "infra"))
        self.assertIn("main checkout (the owner's)", t["note"])
        self.assertNotIn("worktree remove", t["note"])
        self.assertNotRegex(t["note"], r"\s-f\b|--force")

    def test_launch_routes_branch_held_to_the_holder_logic(self):
        o = self.make(floors={"daw": 1})
        o.worktrees = HeldWorktrees(self.tmp, os.path.join(self.tmp, "tv"))
        o.store.add_task("t1", "daw", "rt-engineer", files=["engine/x/**"])
        seen = []
        orig = wt_holder.on_held
        wt_holder.on_held = lambda *a, **k: seen.append(a[1]["id"])
        try:
            o.tick()
        finally:
            wt_holder.on_held = orig
        self.assertEqual(seen, ["t1"])
        self.assertEqual(o.store.get_task("t1")["attempts"], 0)


class RepeatedAlert(support.DaemonCase):
    """`no integrator for Nh` every hour becomes a resolver run."""

    def setUp(self):
        super().setUp()
        self.clock.offset = NOW - __import__("time").time()
        self.o = self.make()
        self.sys = FakeSys()
        th = Thresholds(interval_s=0, notify_repeat_s=600, unowned_max_s=600,
                        escalate_after_s=7200)
        self.sv = Supervisor(self.o, self.sys, th=th, clock=self.clock)
        self.o.supervisor = self.sv
        s = self.o.store
        s.add_task("time.varispeed.engine", "daw", "rt-engineer",
                   state="pr_open", branch="feat/time.varispeed",
                   feature_id="time.varispeed")
        s.set_feature("time.varispeed", pr=769)
        s.advance("time.varispeed.engine", "ci_fix")
        s.set_task("time.varispeed.engine", fix_kind="conflict")

    def sweep(self, step):
        self.clock.offset += step
        self.sv.tick(self.clock(), force=True)

    def resolvers(self):
        return [w for w in self.o.store.tasks(kind="wake")
                if w.get("event") == "stall_resolver"]

    def test_only_notified_until_the_bound_then_a_resolver(self):
        self.sweep(3600)                           # first alert
        self.sweep(3600)
        self.assertEqual(self.resolvers(), [])     # 1 h standing
        self.sweep(3500)
        self.assertEqual(self.resolvers(), [])     # bound not passed
        self.sweep(200)
        rows = self.resolvers()
        self.assertEqual([w["feature_id"] for w in rows], ["time.varispeed"])
        self.assertIn("time.varispeed.engine", rows[0]["brief"])
        self.sweep(600)
        self.assertEqual(len(self.resolvers()), 1)   # one, not one a sweep

    def test_owner_wait_is_not_escalated(self):
        s = self.o.store
        s.add_task("t9", "daw", "rt-engineer", state="pr_open",
                   feature_id="f9")
        s.set_feature("f9", pr=9)
        s.advance("t9", "ci_fix")
        s.set_task("t9", owner="pick the codec licence")
        for _ in range(5):
            self.sweep(3600)
        self.assertNotIn("f9", [w["feature_id"] for w in self.resolvers()])


if __name__ == "__main__":
    unittest.main()
