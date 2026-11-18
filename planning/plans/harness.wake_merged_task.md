# Plan: harness.wake_merged_task - wake of a merged task must not stall the queue

Status: approved
Written by: architect   Architect sign-off: architect 2026-11-18

## 1. Goal
`ownerchat.wake()` (tools/harness/ownerchat.py:115) refuses a task in
blocked/merged/closed and returns `not_relaunchable`. The refusal is right
(relaunching a merged task would redo finished work); the defect is that it is
a dead end: the wake only logs an event, and the agent that asked (the lead)
waits for a relaunch that never comes, so the queue idles.
Decision: a wake for a task in `merged`/`closed` is ignored (state kept,
event `owner_wake` "task is merged, ignored") and the result is `done_ignored`
instead of `not_relaunchable`. Then the daemon makes sure the lead's next
dispatch happens: it calls the same path a finished task uses to pick the next
queue item (`_ensure_wake` of the lead for the track, deduplicated by
`wakes.is_pending`). `blocked` keeps `not_relaunchable` (an owner decision is
pending, nothing to dispatch past).
Rejected: relaunching the merged task (redoes work, may reopen a PR); silent
ignore with no dispatch (the current stall).
Acceptance: unit test in tools/harness/tests: wake on a merged task returns
`done_ignored`, no `not_before` set, exactly one lead wake pending; a second
wake adds none; blocked task still returns `not_relaunchable`.

## 2-6. N/A - harness daemon only, no DAW, UI, plugin or contract change.
## 3. Contracts: N/A - no ADR, no protocol bump (internal result string; the
only consumers are console_verbs._wake text and the event log).

## 7. Tests (tester, pleno)
tools/harness/tests/test_ownerchat_wake.py as above; run with the harness
unittest command used by neighbouring tests.

## Slices
- S1: ownerchat.wake change + test. Grade M / risk med (one module of the
  daemon, not the RT path) -> pleno (sonnet), engineer for tools/harness.
One feature, one PR.

## Unverified
- I did not locate the exact call that dispatches the next item after a task
  merges (flow.py on_*_done / orchestrator `_ensure_wake`); the engineer must
  reuse it rather than add a second path. If the lead was in fact woken by
  the stall check (stall_check._rewake) the fix may belong there instead:
  grep owner_wake events in the log for the stalled case to confirm.
