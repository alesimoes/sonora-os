# Plan: locks-hardening - harness locks hardening (paths, queue hand-off, no unlocked run, pid reuse)

Status: approved   (owner order 2026-11-18 is the approval)
Written by: harness agent   Dispatched by: coordinator   Architect sign-off: owner order, 2026-11-18
Every section is filled or says `N/A - <reason>`.

## 1. Goal and user experience  (architect)
The pipeline's machine lock and the supervisor see the truth:
1. A run's worktree recorded through a symlink (/home/.../sound -> /mnt/dados/...)
   matches the lock entry's real `cwd`: `check_runs` sees the run as building,
   the scheduler's `holder_in_list` finds it, `lock_owner_ended` works.
2. An agent's tool call never loses a lock wait to its time limit: under
   CLAUDECODE (or SONORA_HEAVY_HANDOFF=1) a busy lock queues the command
   (micro-build.sh: the whole micro build) detached and exits 75; the agent
   collects it with `tools/build-wait.sh`.
3. After the wait cap nothing runs without the lock: exit 75, try again.
4. A recycled Linux pid no longer keeps a dead holder alive (start time compared).
Out of scope: merge-when-green / enqueue-pr.sh, CLAUDE.md, the
"launch_failed: already used by worktree" events.
Acceptance: the tests of section 7 pass.

## 2. Design  (visual-designer)
N/A - no UI.

## 3. Contracts and integrations  (architect + owner engineer)
No decided contract changes, so no ADR. Exit codes added, none changed:
build-slot.sh and micro-build.sh 75 = not run, queued detached (hand-off) or
wait cap reached; build-wait.sh 70 also for a job that ended with 75.
`build-slot.sh --free` added. Callers outside tool calls (CI, nightly, the
daemon) see the old blocking behaviour (no CLAUDECODE).
Reserved numbers: none.

## 4. DAW core  (rt-engineer)
N/A - harness only.

## 5. Plugins, DSP, host
N/A - harness only.

## 6. UI
N/A - harness only.

## 7. Tests  (tester)
Regression first, each seen failing on origin/main code:
- `tools/harness/tests/test_lock_hardening.py` (symlink paths, recycled pid).
- `tools/test-build-slot.sh` (wait cap exits 75, --free, recycled pid reaped,
  recycled pid with a running container still held).
- `tools/test-build-job.sh` (hand-off under CLAUDECODE, free lock runs in the
  foreground, HANDOFF=0 waits, job ended 75 -> 70).
- `tools/test-micro-build-native.sh` (busy lock: whole micro build queued, 75).
Acceptance: `python -m unittest discover -s tools/harness/tests` and the three
shell tests pass.

## 8. QA  (tester)
Stub runs above against a temporary lock dir; never the real lock.

## 9. Quality checks
`bash -n`, shellcheck via `tools/pre-pr.sh`; files under ~500 lines
(build-slot.sh ~380); new logic in `tools/harness/lock_path.py`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`,
`build-lock-and-machine.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| all four items | harness agent | L | high | opus | locks-hardening-20261118 | origin/main | tools/build-slot.sh, tools/build-job.sh, tools/build-wait.sh, tools/micro-build.sh, tools/harness/{lock_path,lock_probe,supervisor_sys,build_slot_probe}.py, tests, rules/skills |

Integrator: N/A - one slice.
Single PR title: harness: locks hardening (symlink paths, queue hand-off, no unlocked run, pid reuse)

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Hand-off detection | CLAUDECODE set (agent tool calls), SONORA_HEAVY_HANDOFF overrides; detached runners force 0 so they never loop |
| Race between `--free` and the claim in micro-build | the stage waits in the foreground as before (rare) |
| lock_owner_ended now live on this host | it still kills only via kill_entry (is_holder start check) |

## 13. Done =
- [x] tests of section 7 pass (commands and output in the PR)
- [x] `tools/pre-pr.sh` clean; no file past ~500 lines
