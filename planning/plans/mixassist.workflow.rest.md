# Plan: mixassist.workflow.rest - bus chains as AddInsert plan steps

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15

Not done on main: `engine/control/src/mix_planner.cpp` still pushes
"aux buses cannot hold inserts yet" notes (lines ~557, ~713) and keeps the chain in
`suggestions()`. The blocker is gone: #817 landed and `Applier::insert_strip`
(`common/model/src/apply_applier.cpp`) resolves a bus id to an aux strip and
`kMasterOutput` (0) to the Master, so `AddInsert{track=bus id}` applies today.
This supersedes ADR-0215 ("waits on bus inserts") and delivers ADR-0045 section 5.

## 1. Goal and user experience  (architect)
The Mix Assistant preview lists, after each parallel/reverb/delay aux, a step
"Insert Sonora Compressor on Drums Parallel" with its parameters; Apply creates the
bus, sends and insert in one undo. The "put X on the bus" notes go away.
Out of scope: inventing a Master chain nobody plans today (no planner produces a master
processor), UI changes beyond the existing plan preview.
Acceptance: `ctest -L control -R mix_planner` asserts the AddInsert steps; apply then
undo restores the session.

## 2. Design  (visual-designer)
N/A - the plan preview already renders any step.

## 3. Contracts and integrations  (architect + owner engineer)
None: `AddInsert` and `Plan` are unchanged; no wire or format change. ADR-0252
(supersedes ADR-0215, marks ADR-0045 s.5 delivered). `ParallelSuggestion` /
`ProcessorSetting` stay (preview and `mixplan` tool use them). Reserved: ADR 0252;
protocol none; format none.
Acceptance: ADR + INDEX line.

## 4. DAW core  (rt-engineer)
Planning runs off the audio thread (control module). A helper
`add_bus_insert(plan, bus_step, bus_id, ProcessorSetting, next_id)` in a new
`engine/control/src/mix_planner_inserts.cpp`. mix_planner.cpp is 871 lines: first move
the duplicated `add_aux` lambdas of the parallel and reverb planners there, as a
refactor commit of its own, then the feature commit. The step `needs` the AddBus step;
slot 0; insert id from the carried `next` counter; `PluginRef{Lv2, uri, name}`; params
from `ProcessorSetting`. If the bus already exists no insert is added (note stays).
The helper accepts `kMasterOutput`; no planner uses it yet.
Acceptance: `propose_mix_plan(All)` re-indexes `needs` correctly with the extra steps.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
Verify the URIs the planners use (`urn:sonora:native:compressor|saturator|...`) are the
ones the host loads. If one cannot be resolved the planner emits the note instead of an
insert; the check is an injected `PluginCatalog` interface (fake in tests).
Unverified: that installed URIs match; settle by grep in `plugins/native` and a host
load test (researcher if the grep is inconclusive).

## 6. UI  (ui-engineer)
N/A - plan preview unchanged. Regenerate a screenshot only if a scene's text changes.

## 7. Tests  (tester)
`engine/control/tests/test_mix_planner.cpp` is 558 lines: add
`test_mix_planner_inserts.cpp` (parallel, reverb/delay, existing bus, unloadable plugin,
`needs` order, apply+undo, re-proposal no-op). Label: `control`.
Acceptance: `tools/micro-build.sh` output pasted.

## 8. QA  (tester)
Session with drums and bass: Mix Assistant All, Apply, inserts on both aux strips in the
mixer; undo removes bus, sends and inserts together.

## 9. Quality checks
No RT code. Reviewer focus: id counter carried across planners, `needs` indices after the
join, no insert on a bus the plan did not create. Docs: ADR-0045 note,
`brain/research/mixassist-workflow-verification.md` remaining-work line.

## 10. Code standards
`.claude/rules/code-structure.md` (split before growing), `testing-and-flakes.md`,
`gates-and-checks.md`.

## 11. Dependencies and order
Refactor commit, then feature commit, same branch.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| split add_aux into mix_planner_inserts.cpp | refactor-engineer | M | low | sonnet | mixassist-rest/split | main | engine/control/src/mix_planner*.cpp |
| AddInsert steps + catalog check + tests + ADR-0252 | dsp-engineer | M | low | sonnet | mixassist-rest/steps | split | same, tests, brain |
Integrator: dsp-engineer.
Single PR title: mixassist.workflow.rest: bus chains become AddInsert plan steps

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Master chain | not planned; helper supports it, no planner emits one |
| Plugin URI not loadable | emit note, no insert |

## 13. Done =
- [ ] slices merged into the feature branch
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
