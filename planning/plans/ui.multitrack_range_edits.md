# Plan: ui.multitrack_range_edits - Automation dip and range edits on several tracks

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-09
ADR: ADR-0363 (`brain/decisions/ADR-0363-multitrack-range-edits-and-automation-dip.md`).
Protocol: no bump (Interface-domain commands only; 122 stays free).
Owner request (2026-12-09): range on 6 guitar tracks, lower X dB there in
every track's automation at once; move / clip gain / fades on a multitrack
selection must act on all selected tracks.

## 1. Goal and user experience  (architect)
1. The user drags a range across N tracks (or Ctrl-clicks names, then drags).
2. Edit > Automation > **Dip Volume...** (`automation.dip`, Ctrl+Alt+D, also
   in the track and range context menus) opens the Dip dialog: dB (default
   -3.0, -60..+12), ramp in ms (default 50), ramp out ms (default 50), lane
   Volume | Trim (default Volume). Header names the N tracks and the range.
3. OK writes the dip into each track's lane, relative to what is there; one
   undo "Undo Automation Dip". The volume lane of each track is shown after.
   Tracks in Off mode and clamped tracks are named in a notice.
4. `automation.dip.repeat` re-applies the last values without the dialog.
5. With the same range: Nudge (`nudge.forward/back`) and a body drag inside
   the range move all regions of the range on all N tracks together; clip
   gain (dialog / nudge clip gain) applies to every region in range, only
   inside the range; fades and cut/copy/paste act on all N tracks
   (non-contiguous picked tracks included).
Out of scope: multi-region selection by click (separate item), curved
automation segments, groups/VCAs writing automation.
Acceptance: the QA scenarios of section 8 pass.

## 2. Design  (visual-designer)
N/A for a new faceplate: the Dip dialog reuses `FadesDialog.qml`'s layout
(three numeric fields + lane combo + header + OK/Cancel). ui-engineer builds
it; no assets.

## 3. Contracts and integrations  (architect + rt-engineer)
Deliverables / paths:
- `contracts/api/include/sonora/command.h`: `automation.dip`,
  `automation.dip.repeat` (CommandTarget::None, CommandDomain::Interface);
  `tools/contracts-lock.sh`.
- `common/model/include/sonora/model/automation_dip.h` (new, not appended to
  operations.h/model.h): `DipRequest`, `DipPlan { Compound compound;
  std::vector<Id> clamped, off_mode; std::string refusal; }`,
  `plan_automation_dip(const Snapshot&, const DipRequest&)` declared, with a
  first implementation that refuses everything (fake) and a test of the
  refusals (empty tracks, from >= to, db out of range).
- ADR-0363 (this PR carries it as Proposed; contract PR flips to Accepted).
Reserved numbers: ADR-0363; protocol none (122 untouched); session format none.
Acceptance: `ctest -L model -R automation_dip` and the command-table test in
`contracts/api/tests` pass.

## 4. DAW core  (rt-engineer)
No RT change: the engine plays lanes it already plays.
Deliverables / paths (`common/model/src/`, new files, each < 500 lines):
- `automation_dip.cpp`: the planner per ADR-0363 §1 (curve evaluation linear
  in dB, envelope, union of points, at most two points per frame, seeding from
  `TrackMix::gain_db`, clamp, proportional ramp shrink, refusals).
- `range_shift.h/.cpp`: `plan_range_shift(Snapshot, tracks, from, to, delta,
  follows_edit, next_id)` -> Compound of SplitRegion at the edges + MoveRegion
  (clip groups expanded) + EditAutomation when follows-edit.
- `range_clip_gain.h/.cpp`: `plan_range_clip_gain(Snapshot, tracks, from, to,
  db, ramp)` -> Compound of SetRegionGain (whole region: gain_db; cut region:
  gain_line points inside the range only; line points are SOURCE frames).
Acceptance: unit tests of section 7 pass; replaying each Compound through
`apply` then undo returns the snapshot byte-for-byte (canonical JSON).

## 5. Plugins, DSP, host
N/A - no processor or host change.

## 6. UI  (ui-engineer)
Deliverables / paths (`ui/qt/src`, `ui/qt/qml`):
- `range_targets.h/.cpp`: `range_targets(const Selection&)` (run or picked,
  ascending). Replace the `span()` loops in `edit_automation.cpp`
  (`lane_range_tracks`), `edit_clipboard_ops.cpp`, `edit_fade_plan.cpp`.
- `edit_automation_dip.cpp`: `EditController::automation_dip(DipArgs, why)`
  calls the planner, `submit_compound(..., "Automation Dip")`, shows the
  lane, sets the notice; `session_model_commands` registers both commands.
- `qml/AutomationDipDialog.qml` + EditMenu entry + context menus.
- `edit_separate.cpp` nudge and `edit_gestures.cpp` body drag: with a range
  on >1 target tracks and the drag starting inside it, call
  `plan_range_shift`; else today's single-region path.
- `edit_clip_gain.cpp`: with a range, call `plan_range_clip_gain`.
- keymaps: `Ctrl+Alt+D` in `keymaps/protools.json` and `logic.json`.
- Manual: `docs/user/automation-and-range-edits.md` (new): Dip, range
  nudge, range clip gain, what Off mode means for the dip.
Acceptance: QML and controller tests of section 7 pass.

## 7. Tests  (tester)
- Model (`common/model/tests/test_automation_dip.cpp`, label `model`): no lane
  (seed from fader); flat lane; lane with points inside and outside (outside
  unchanged, inside offset exactly); ramps longer than range; step points at
  the edges; clamp at kMinGainDb; VolumeTrim lane; 6 tracks -> one Compound,
  one undo restores all; 300 tracks -> refused.
- `test_range_shift.cpp`, `test_range_clip_gain.cpp` (label `model`):
  alignment kept across tracks, edge splits, follows-edit automation, undo.
- UI (`ui/qt/tests/test_automation_dip.cpp`, `test_range_edits.cpp`, label
  `ui`): command dispatch with argument, picked tracks, Off-mode notice,
  hidden lanes are still written, nudge with range, clip gain with range,
  fades on picked tracks.
- QML (`ui/qt/tests/qml/tst_automation_dip_dialog.qml`): fields, defaults,
  limits, OK disabled without a range.
- Keymap conflict test covers Ctrl+Alt+D.
No wall-clock waits. `tools/local-ci.sh --dry-run`: not run (owner's machine
busy, 2026-12-09); the implementer pastes it in the PR.

## 8. QA  (tester)
1. 6 guitar tracks with existing volume rides; range 1:10-1:14; Dip -4 dB,
   50/50 ms: each lane drops 4 dB on the plateau, rides kept, outside
   unchanged; one Ctrl+Z restores all six; play it and hear it.
2. Same with picked non-contiguous tracks.
3. Range nudge of 3 tracks by the nudge value: regions stay aligned; undo once.
4. Range clip gain -6 dB on a range cutting regions: only the range changes.
5. Fade in on a range across 4 tracks: all four faded.

## 9. Quality checks
RT audit: not needed (no RT code), code-reviewer confirms. ASan/TSan: nightly.
Files < 500 lines (`edit_automation.cpp` is near it: the dip goes in a new
file). Review focus: exact curve math, id reservation in Compounds (strictly
increasing from next_id, split_right_id reserved), member cap.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; `.claude/context/ui.md`, `model-contracts.md`.

## 11. Dependencies and order
PR 1 (contract) -> PR 2 (model + UI of the dip, end to end) -> PR 3 (range
nudge/drag + range clip gain + range_targets in fades/clipboard). Grouped by
context, three PRs instead of six; PR 2 and 3 slices may run in parallel
after PR 1 but PR 3 rebases on PR 2 (both touch session_model_commands).

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract | rt-engineer | S | high | opus | feat/range-edits-contract | main | command.h, automation_dip.h, fake, test, ADR |
| B dip planner | rt-engineer | M | med | sonnet | feat/automation-dip/model | A | common/model/src/automation_dip.cpp, tests |
| C dip UI+docs | ui-engineer | M | med | sonnet | feat/automation-dip/ui | A | edit_automation_dip.cpp, range_targets.*, QML, keymaps, docs |
| D range shift + clip gain planners | rt-engineer | L | med | sonnet | feat/range-edits/model | A | range_shift.*, range_clip_gain.*, tests |
| E range nudge/drag/gain UI | ui-engineer | M | med | sonnet | feat/range-edits/ui | B+C merged | edit_separate, edit_gestures, edit_clip_gain, fade/clipboard targets |
| F tests + QA | tester | M | low | sonnet | per PR | B..E | tests of section 7, QA of section 8 |

Risk is med for B/D: a wrong planner breaks one feature and is undoable; the
model's `apply` still validates every member. A is high (contract).
Integrator: ui-engineer of C for PR 2, of E for PR 3.
PR titles: "contracts: automation.dip commands and planner header (ADR-0363)";
"Automation Dip on a multitrack range, one undo (ADR-0363)";
"Range nudge, drag and clip gain on every selected track (ADR-0363)".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Relative or absolute dip? | Relative in dB, existing automation kept. |
| Volume or Trim lane? | Volume; Trim as option. |
| Track in Off mode? | Write anyway, notice names it, mode untouched. |
| Ramps where? | Inside [t1,t2]; shrink in proportion if too long. |
| Lanes hidden / not selected? | Still written; lane shown afterwards. |
| Nudge range cutting a region? | Split at the edges, move the inside (researcher to confirm PT). |
| Clip gain range cutting a region? | Gain-line points inside the range only. |
| More than 256 members? | Refuse with a message, never truncate. |
| Shortcut? | Ctrl+Alt+D, conflict test decides; else menu only. |
| Edit groups extend targets? | Yes only through today's selection rule; no new group logic. |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
