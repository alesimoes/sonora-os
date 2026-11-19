# Plan: plan-step-typeerror - tick step `plan` raises TypeError every tick

Approved by: owner order 2026-11-18 (coordinator brief). Grade M, risk high
(harness scheduler) -> senior.

## 1. Goal and user experience  (architect)
The daemon's `plan` step stops failing, so launches happen every tick again.

## 2. Design  (visual-designer)
N/A: no UI.

## 3. Contracts and integrations  (architect + owner engineer)
N/A: no contract or wire change.

## 4. DAW core  (rt-engineer)
N/A.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A.

## 6. UI  (ui-engineer)
N/A.

## 7. Tests  (tester)
`tools/harness/tests/test_plan_track_none.py`: plan with an engineer task
whose track is None; hw_defer simulation task of a trackless wake takes the
feature's track. Both written first and seen failing.

## 8. QA  (tester)
Replay `scheduler.plan` on a copy of the live state.json (scratch dir).

## 9. Quality checks
`tools/pre-pr.sh`; related harness suites.

## 10. Code standards
Small helper `_sim_track` in hw_defer; one-line safe key in the scheduler.

## 11. Dependencies and order
None.

## 12. Risks and open questions
Existing rows with track None stay in the store; the safe sort key serves
them last. Default: no data migration (the live state is off-limits).

## 13. Done =
Tests green, live-state replay plans without error, PR open.
