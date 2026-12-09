# Plan: ui.automation_lane_scale - Short, adjustable vertical scale for automation lanes

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-09
ADR: ADR-0364 (proposed in this plan PR, accepted with the feature PR).

## 1. Goal and user experience  (architect)
The owner opens the Volume (or Volume Trim, Pan) lane of a track and sees a
short window, ±6 dB around the value at the edit cursor, with a gridline each
1 dB and labels each 3 dB. He drags a breakpoint: a read-out shows "-7.5 dB",
the value snaps to 0.5 dB, holding Ctrl gives free values. The lane header's
scale menu offers ±3, ±6, ±12, ±24 dB, Fit and Full (today's taper view).
Alt+wheel over the lane zooms the span, Shift+wheel scrolls the centre; keymap
commands zoom in/out/fit. Dragging is smooth: only that lane redraws.
Out of scope: persisting the window in the session; plugin lanes (not
disclosed yet); changing the engine's automation or the dip (ADR-0363).
Acceptance: QA scenarios of section 8 pass; on a 40-track synthetic session a
point drag keeps frame p99 under 16.7 ms on the reference machine
(`--measure`, see ui.render_performance).

## 2. Design  (visual-designer)
Spec only, no assets: gridline colours (1 dB minor, 3/6 dB major with label,
0 dB/unity line stronger), the out-of-range edge tick, read-out bubble (theme
font, offset above the pointer, clamped inside the lane), scale menu entries
in the lane header. Deliverable: `docs/design/automation-lane-scale.md`.
Acceptance: the ui-engineer can build from it without a question.

## 3. Contracts and integrations  (architect + ui-engineer)
No cross-module contract: no `contracts/`, wire, protocol or session-format
change. The UI-local seam is the pure header `ui/qt/src/lane_scale.h`
(ADR-0364 §1) with its unit test; it lands in the feature PR, not a separate
contract PR, because nothing outside `ui/qt` depends on it.
Reserved numbers: ADR-0364. Protocol: none. Format: none.
Acceptance: `lane_scale.h` includes no Qt header; `tools/pre-pr.sh` clean.

## 4. DAW core  (rt-engineer)
N/A - view and input only; values written are ordinary `EditAutomation` ops
the model already validates.

## 5. Plugins, DSP, host
N/A - no processor involved.

## 6. UI  (ui-engineer)
- R (refactor PR, before the feature): move autolane drawing out of
  `timeline_scene.cpp` (885 lines) into `timeline_scene_autolane.cpp`, and the
  automation drag handlers out of `edit_automation.cpp` (571) into
  `edit_automation_drag.cpp`. No behaviour change.
- A `lane_scale.h/.cpp`: spans, linear-dB mapping, gridlines, snap, fit
  (ADR-0364 §1-2).
- B scale state and input: `EditController` per-lane `LaneScale`,
  `autolane_y/autolane_position` take it; lane header scale menu
  (`TrackHeader.qml` lane row or a new `AutomationLaneScaleMenu.qml`);
  Alt+wheel / Shift+wheel in `edit_gestures.cpp`; keymap commands
  `automation.lane_zoom_in|zoom_out|fit` in `keymaps/protools.json`,
  `keymaps/logic.json`; snap and Ctrl-free in `edit_automation_drag.cpp`.
- C drawing and drag layer: gridlines and edge ticks in
  `timeline_scene_autolane.cpp`; `drag_lane` layer in `scene_item.h/.cpp`
  (ADR-0364 §5) with the read-out label.
- Docs: `docs/user/automation-and-range-edits.md` gains a "Lane scale"
  section (file created by #1294; append after it merges).
Collision with PR #1294 (automation dip): it touches `edit_controller.h/.cpp`,
`session_model.h`, `session_model_commands*.cpp`, `range_targets*`,
`edit_automation_dip.*`, `AutomationDipDialog.qml`, `EditMenu.qml`,
`Main.qml`, keymaps and that doc. This plan never touches
`edit_automation_dip.*`, `range_targets*`, `session_model_commands*.cpp` or
`AutomationDipDialog.qml`; slices B, C and docs start only after #1294 merges
(they share `edit_controller.h`, keymaps, the doc). R and A may start now.
Acceptance: section 7 tests pass; no file grown past ~500 lines.

## 7. Tests  (tester)
- `ui/qt/tests/test_lane_scale.cpp`: mapping round-trip, Full equals
  `lane_position`, gridline step 1/3/6 by px height, snap 0.5/1 dB and free,
  fit with margin, centre rounding, pan spans.
- `ui/qt/tests/test_automation_drag_snap.cpp`: a drag through EditController
  yields an `EditAutomation` with snapped values; Ctrl gives the raw value;
  points outside the window untouched.
- `ui/qt/tests/test_timeline_drag_layer.cpp`: during a drag the content scene
  is not rebuilt (content build counter unchanged), the drag layer holds the
  lane; on release content rebuilds once.
- Keymap conflict test (existing) covers the three new commands.
Label: the ui module's ctest label (wire new targets in root `CMakeLists.txt`).
Command: `tools/micro-build.sh` (through the lock); paste output in the PR.

## 8. QA  (tester)
1. Volume lane at default: ±6 dB, gridline each 1 dB; set -3, -2, -1 dB points
   exactly by drag (read-out matches, values in event list match).
2. Ctrl-drag gives -2.37 dB style values.
3. Switch ±3/±12/±24/Fit/Full; Full looks as before this change.
4. Alt+wheel zoom, Shift+wheel scroll, keymap zoom/fit in both keymaps.
5. Point outside the window shows the edge tick and is not moved.
6. Drag on a 40-track synthetic session: `--measure` frame p99 during drag.
7. Undo of a drag is one step; automation dip still works afterwards.

## 9. Quality checks
No RT path touched (no rt-safety-auditor). ASan on the ui tests in nightly.
Code review focus: no Qt in `lane_scale.h`; drag layer releases nodes; no
content rebuild per mouse move. Files under ~500 lines after R. Docs: user doc
section and ADR-0364 status flip to Accepted in the feature PR.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `.claude/context/ui.md` (if present), ADR-0006
(scene graph), ADR-0027 (automation editing).

## 11. Dependencies and order
Two PRs, grouped by context: PR 1 refactor (R, may start now), PR 2 feature
(A + B + C + docs, after #1294 and PR 1 merge). A may be written on PR 2's
branch before #1294 lands; B/C rebase on main after it.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| R split files | refactor-engineer | M | med | sonnet | refactor/autolane-split | main | timeline_scene*.cpp, edit_automation*.cpp, CMakeLists |
| D design spec | visual-designer | S | low | haiku | feat/lane-scale/design | main | docs/design/automation-lane-scale.md |
| A lane_scale | ui-engineer | M | med | sonnet | feat/lane-scale/model | main | lane_scale.h/.cpp, test_lane_scale.cpp |
| B state+input | ui-engineer | M | med | sonnet | feat/lane-scale/input | A, R, #1294 merged | edit_controller.h/.cpp, edit_gestures.cpp, edit_automation_drag.cpp, lane menu QML, keymaps |
| C draw+drag layer | ui-engineer | L | med | sonnet | feat/lane-scale/draw | A, R | timeline_scene_autolane.cpp, scene_item.h/.cpp |
| T tests+QA | tester | M | low | sonnet | feat/lane-scale/tests | B, C | tests of section 7, QA of section 8 |

Risk med: a mistake breaks one feature of one screen; no contract, RT or storage.
Integrator: ui-engineer of B.
PR titles: "refactor: split autolane drawing and drag handlers out of timeline_scene/edit_automation";
"Automation lane vertical scale, 1 dB grid, snap and fast drag (ADR-0364)".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Default span? | ±6 dB. |
| Centre of the window? | Lane value at the edit cursor, rounded to 1 dB; 0 dB for empty Trim. |
| Persist window per lane? | No in v1; follow-up as UI settings if asked. |
| Snap step? | 0.5 dB up to ±6, 1 dB wider; Ctrl = free. |
| Grid step? | 1/3/6 dB, smallest keeping lines ≥ 6 px apart. |
| Mapping inside window? | Linear dB; Full keeps the taper. |
| Pan? | Spans 25/50/100 %, snap 1 %. |
| Shortcuts clash? | Keymap conflict test decides; menu-only on clash. |
| Applies to Thin tolerance? | No; Thin keeps 0.25 dB (automation_edit.h). |

## 13. Done =
- [ ] contract PR merged (N/A: UI-local seam, ships in the feature PR)
- [ ] refactor PR merged; every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
