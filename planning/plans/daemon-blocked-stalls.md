# Plan: daemon-blocked-stalls - the daemon stops stalling on blocked tasks

Status: approved
Written by: harness-engineer   Dispatched by: coordinator   Architect sign-off: owner order 2026-11-18 (amended the same day)

## 1. Goal and user experience  (architect)
The daemon no longer sits on `blocked` tasks that nobody will ever act on.
Owner rule (2026-11-18): nothing waits on the owner for hardware or a human
test. Such a task is finished against a simulation (fake device, recorded or
synthetic fixtures, loopback, injected clock) and merges; the real check is
one line of the deferred final-acceptance list (`final-acceptance.md` in the
daemon's runtime dir, see `planning/FINAL-ACCEPTANCE.md`), run at the end of
the project, never a blocker and never counted against a pool floor.

Defects fixed:
1. `triage_sweep` logged only a count; it now names the task ids.
2. `status.json` built `blocked_reason`/`held_by` from work tasks only; a
   feature held by a blocked wake now shows that wake and its note.
3. `feature_sync.sync_one` saw only work tasks, so a feature whose only
   task was a wake never closed; it now falls back to every task.
4. (replaced by the amendment) a hardware/human-only block is deferred by
   `harness/hw_defer.py`: closed when a simulation already covers it, sent
   back to `building` to write one (work task), or closed with a
   `<feature>.simulation` work task queued (plan wake); the real check is
   appended to the final-acceptance list. Both the agent-report path
   (`_on_agent_blocked`) and the hourly sweep use it.
5. A plan that names no ADR file releases the ADR the daemon reserved
   (`harness/adr_release.py`, `Store.release`) instead of being refused.
6. Daemon stdout rotation: not done (not trivial without touching the
   launcher the live daemon runs); follow-up.
7. (owner, 2026-11-18) heavy-lock alerts (`check_lock`, check `lock`) no
   longer raise a desktop toast: `lock` joins `QUIET_CHECKS`; the console
   alert and lock_reap are unchanged (`tests/test_quiet_lock_alert.py`).
Out of scope: owner-decision asks other than hardware (owner_infer still
marks them); removing the now mostly unused remainder parking code.
Acceptance: `tools/harness/tests/test_daemon_blocked_stalls.py` passes.

## 2. Design
N/A - harness only, no UI.

## 3. Contracts and integrations
N/A - no header, wire or format change; no ADR needed (behaviour recorded here).

## 4. DAW core / 5. Plugins / 6. UI
N/A - harness only.

## 7. Tests  (harness-engineer)
`tools/harness/tests/test_daemon_blocked_stalls.py` (one test per defect);
`test_owner_route.py` and `test_remainder_park.py` updated to the new rule
(a hardware block is deferred, not parked; legacy parks are built directly).
Acceptance: harness unittest discover green except failures that exist on main.

## 8. QA
After merge and the coordinator's daemon restart: the hourly sweep log names
ids; hardware-blocked tasks leave `blocked`; `final-acceptance.md` grows.

## 9. Quality checks
New logic in new modules (`hw_defer.py`, `adr_release.py`); `store.py` was
already over 500 lines and gains one 11-line method (a split is a refactor,
which never shares a PR with a feature).

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| all | harness-engineer | L | high | opus | fix/daemon-blocked-stalls | origin/main | tools/harness/*, tools/orchestrator.py |
Integrator: N/A - one slice.
Single PR title: harness: no more stalls on blocked tasks (hardware deferred to simulation + final acceptance)

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| A note wrongly read as "simulation exists" closes a task | needs both a simulation word and a pass/covered word; the real check is still recorded |
| Where the final-acceptance list lives | daemon runtime dir (the daemon never commits to planning/); the coordinator copies it into planning/FINAL-ACCEPTANCE.md |

## 13. Done =
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] `tools/pre-pr.sh` clean
