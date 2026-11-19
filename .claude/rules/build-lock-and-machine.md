# Build lock and the machine

- One heavy build or test at a time on the machine, through
  `tools/build-slot.sh COMMAND...` (queue, then run). Why: 2026-11-05 agents
  building outside the lock overloaded the machine and every build slowed.
- Write the whole slice first; at most three build cycles per task; narrowest
  target; keep the build directory (incremental); no second container for the
  same worktree; never wait on a build.
- The full local CI (all tests, sanitizers) is the orchestrator's, not an
  agent's. An agent runs its module's tests (`ctest -L <label>`) and no more.
- Never touch the live daemon's checkout, its `.micro-build` output, its
  database or its lock directory. Never `git switch`, `reset` or `checkout`
  in a checkout you were not given. Why: an agent switched branches in the
  orchestrator's checkout (2026-11-06) and broke a run.
- Work only in your own worktree. Another worktree is read-only to you, and
  not even that unless the task names it.
- Stop what you started (`docker ps`, `ps -ef`) before reporting. No
  `run_in_background`, `nohup`, `&`, or polling loops.
- A build longer than the 10-minute tool limit is the one exception, and only
  this way: `tools/build-slot.sh --detach COMMAND...` (queues for the lock,
  ends by itself), collected with `tools/build-wait.sh` (bounded; exit 75 =
  call again). Why: UI slices bounced three times on a build that was only
  slow (2026-11-13).
- Never wrap `tools/build-slot.sh` or `tools/micro-build.sh` in `timeout`.
  Under a tool call they no longer wait on a busy lock: they queue the work
  detached and exit 75; you collect it with `tools/build-wait.sh` (75 = call
  again, 70 = start it again). Why: `timeout 590` killed 17 of 49 lock waits
  in one night before any build started (2026-11-17).
- Without the lock nothing runs: after the wait cap `build-slot.sh` exits 75
  (try again later), it never runs the command unlocked.
