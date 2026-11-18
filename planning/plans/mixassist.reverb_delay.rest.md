# Plan: mixassist.reverb_delay.rest - reverb/delay as aux inserts, RT60 and pre-delay measured

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-18

Decision: `planning/plans/mixassist.workflow.rest.md` does NOT cover this item
(it is about the parallel planner's chain) but nothing remains to build either.
Both halves of this item are already on origin/main. No code slice, no new ADR.
This plan records the evidence and what is left, so the item can be closed
without inventing a change (closure-only result).

## 1. Goal and user experience  (architect)
Item text: apply reverb/delay settings as aux insert steps; measure RT60 and
pre-delay from the reference audio; the listening check is a hardware run.
State on main (checked 2026-11-18 on c35029649):
- Aux inserts: `ReverbDelayPlanner` emits `AddInsert` slot 0 on each aux it
  creates (#849, ADR-0128 status note, asserted by `test_space_inserts` in
  `engine/control/tests/test_mix_planner_inserts.cpp`); the shared builder and
  catalog check came with #878 (ADR-0252, item `mixassist.workflow.rest`, done).
- Measurement: `engine/control/src/space_measure.cpp` (`measure_space`,
  `measure_space_file`, `to_reference`; RT60 by Schroeder T20, pre-delay, DRR,
  echo delay and level, tempo), tests in `engine/control/tests/test_space_measure.cpp`,
  wired into `sonora-mixplan --reference REF.wav` (`mixplan_main.cpp`). It reads
  music, not only impulse responses, which ADR-0128's note says it does not;
  that note is stale for `plugins/analyze/reverb_measure.h` only.
- Listening check: run sheet `docs/exit-tests/mixassist-reverb-delay-listening.md`
  (#976), "not yet run" - a human/hardware step (ADR-0183).
Out of scope: any UI beyond the plan preview (no app screen calls the planners
today; `mixplan` is the entry point), Master chain, MIDI, video, surround,
`claude.assistant`, AAF.
Acceptance: `ctest -L control -R "mix_planner|space_measure"` passes on main
(already the PR gate's micro build); nothing to add.

## 2. Design  (visual-designer)
N/A - no screen.

## 3. Contracts and integrations  (architect + owner engineer)
None. No wire, format or protocol change. ADR: none needed (ADR-0128 status note
and ADR-0252 already decide it). Reserved: ADR none; protocol none; format none.

## 4. DAW core  (rt-engineer)
N/A - planning runs in the control module off the audio thread; nothing to add.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - `urn:sonora:native:reverb` and `:delay` exist in `plugins/native`; the
catalog check is in ADR-0252.

## 6. UI  (ui-engineer)
N/A - see section 1. Wiring the Mix Assistant into a window is not part of this
item's text and no BACKLOG line asks for it; if the owner wants it, it is a new item.

## 7. Tests  (tester)
N/A - covered by the two suites above. No new test.

## 8. QA  (tester)
The hardware run: follow the run sheet on a reference we recorded (ADR-0011 4.6,
no commercial IR), `sonora-mixplan SESSION space --reference REF.wav`, compare
the printed RT60 and pre-delay with the known room, accept, listen, undo.
A human ticks the sheet on the commit they ran.

## 9. Quality checks
No RT code. Docs: optionally correct the stale sentence in ADR-0128's status note
(the engine measures music in `space_measure`, #437) in the closure commit.
Unverified: whether estimates on real material match the room (needs the run).

## 10. Code standards
`.claude/rules/gates-and-checks.md`: a check not run is unverified, not passing.

## 11. Dependencies and order
No slices; no PR for code. Closure: the coordinator's batched closures PR cites
`mixassist.reverb_delay.rest`, evidence #849, #878, #437, #976. Open part left:
`listening check on real material (hardware run, run sheet)`.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| none | - | - | - | - | - | - | - |

Waits on the owner: only the hardware listening run.
