# Plan: launch-failed-worktree - dead locked worktrees no longer block launches

Approval: owner order 2026-11-18 (coordinator brief). Grade M, risk high
(build system / daemon), tier senior.

## 1. Goal and user experience  (architect)
The daemon logged 25 `launch_failed` events "'feat/<item>' is already used by
worktree at '.../.git/worktrees/agent-X/C:/source/sound/...' (it is a locked
worktree (a live agent's))". The holders are worktrees registered when the
repository lived on Windows: locked by a Claude Code agent (Windows pid), gitdir
`C:/...`, nonexistent on Linux. `wt_holder` read LOCKED as "a live agent, wait
300 s", forever. Goal: such a dead registration is released and the task
relaunches on the next tick without spending an attempt.

## 2. Design  (visual-designer)
N/A: no UI.

## 3. Contracts and integrations  (architect + owner engineer)
N/A: no contract; internal to `tools/harness`.

## 4. DAW core  (rt-engineer)
N/A.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A.

## 6. UI  (ui-engineer)
N/A.

## 7. Tests  (tester)
`tools/harness/tests/test_wt_orphan.py`: temp repo, locked worktree whose
gitdir is rewritten to `C:/...` and directory removed; `ensure` raises
BranchHeld, `on_held` frees it, the next `ensure` succeeds, branch kept. A
locked worktree that exists is still LOCKED.

## 8. QA  (tester)
Harness suite before/after (same pre-existing failures, no new ones).

## 9. Quality checks
`tools/pre-pr.sh`. No check loosened.

## 10. Code standards
New module `wt_orphan.py` (~40 lines); `wt_holder.py` gets a few lines.

## 11. Dependencies and order
None. Reaches the daemon when merged and the coordinator restarts it.

## 12. Risks and open questions
- Removing a live agent's worktree: excluded, only a registration whose path
  does not exist on disk is released (no checkout = no run, no unsaved work).
- `git worktree prune` also drops other unlocked registrations with missing
  checkouts: that is git's own safe cleanup; locked ones stay.
- Default taken: no unique branch per attempt (the rule "new name" is per PR;
  a relaunch must continue its branch).

## 13. Done =
Regression test green, suite without new failures, PR open with evidence.
