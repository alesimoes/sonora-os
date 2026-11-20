# Plan: ui.insert_panel_layout - one layout system for the generic Insert panel (nothing overlaps, nothing clipped)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-20

Origin: owner request of 2026-11-20 ("precisamos revisar o design dos
plug-ins para as coisas nao ficarem encavaladas"), with a screenshot of the
Sonora Delay (mono) panel. Not done on main (`git log origin/main -S
'minCellWidth'` and a grep of `ui/qt/qml` find no layout system; no BACKLOG
line). The coordinator adds the BACKLOG line; this plan edits neither
BACKLOG nor progress.

## Findings (why the controls overlap, from the code)

All of it is `ui/qt/qml/InsertPanel.qml` (404 lines), the section loop at
~236-400. The panel is generic: it draws `panelSections` (from the plug-in's
`ParamInfo` + `descriptor.json` hints, `engine/control/src/descriptor_hints.cpp`)
and knows nothing about content. Root cause: **cells have fixed heights, but
their content has a variable height.**

1. A `choices` parameter (`Widget::Choice`, `Unit::Choice`, `steps` up to 18
   for the delay's note values `note_l` / `note_r`, `delay.cpp:26,29`) is a
   cell with `height: 36` fixed. Inside it a `Flow` of `SButton`s (24 px
   high, 2 px spacing) is anchored `verticalCenter` and is only as wide as
   the panel minus the 104 px name column. 15-18 buttons wrap to 3 rows
   (about 78 px). A 36 px cell holding a 78 px Flow spills about 21 px above
   and below: over the previous row's knob value ("37..." under "Time
   left") and the next row's name. This is the overlap in the screenshot.
2. The `Flow` that holds the cells mixes 84 px knob cells and full-width
   choice cells. The choice cell is wider than the space left on the row, so
   it breaks to a new line; the knob before it is alone on its row, and the
   toggles (`Enabled`, `Tempo sync`, `Link right to left`) take a whole
   84 px x 108 px cell each for a 26 px button: the big gaps.
3. Names are `elide: Text.ElideRight` in a width fixed at 84 px minus 4 (knob
   cell) or 104 (row): "Link right to l...", "Tempo (witho..." are cut
   with no tooltip and no second line.
4. Nothing checks it: the width is `Math.min(456, parent.width - 2*space6)`,
   not user-resizable; `columns = floor(width / 84)` is the only responsive
   rule and it never looks at what a cell contains. No test measures any
   rectangle (`ui_plugin_panel_meters` only checks graphs and order).
5. Scale: 22 of the 36 native plug-ins declare `Unit::Choice` (mastering,
   deesser, mixbus, saturator, limiter, chorus, multiband, tube, fet,
   compressor, tuner, gate, delay, passiveeq, eq, tremolo, phaser, tape,
   opto, vocal_balance, transformer, varimu); each has the same defect
   whenever a choice has more labels than fit on one line.

## 1. Goal and user experience  (architect)

The generic panel lays every control out on a column grid, from a content
measure and not from a fixed height.

- **Cells.** Every control is a cell with a `minimum size` computed from its
  content: name (wraps to at most 2 lines; tooltip with the full name when
  it is still cut), control, value readout. A cell never overlaps another:
  its height is `implicitHeight` of its content, never a constant.
- **Column grid.** Section body = grid of `columns = max(1, floor(width /
  cellMin))` equal columns (`cellMin` = 88 px, knob 64 + margin). Knobs,
  faders and toggles are 1 column cells and align across rows; a toggle is a
  compact cell (name above the button, 52 x 26) and the toggles of a section
  share a row. Knob: name above, knob, value readout under it (already so).
- **Choices.** `steps <= 6` and the labels fit: a segmented control (one row,
  equal-width segments, spans `min(columns, ...)` columns, own full row).
  `steps > 6` or labels that do not fit in one row: a **drop-down** (a
  `ComboBox`-style popup list, the current label shown, up and down keys and
  the mouse wheel step it). Never a wrapped button grid. The delay's 18
  note values become one drop-down per channel, "1/4" shown. A choice cell
  spans the full row (name left on wide, above on narrow), height from its
  content.
- **Labels never clipped.** Wrap, up to 2 lines. Only a name still wider
  than the cell after 2 lines is elided, and then it carries a tooltip with
  the full text. A value readout is never elided: the cell grows
  (`cellMin` is raised for a section whose longest readout needs it, to a
  cap of 132 px) and the readout is `Text.Fit`-shrunk only below 10 px.
- **Sections.** Header row (name, chevron) collapses its body; state kept per
  plug-in kind and section name in `QSettings` (`insertPanel/<kind>/<section>`);
  default expanded, except sections the hints mark `advanced` (default
  collapsed; no such hint exists yet, so every section is expanded in v1).
- **Width.** The panel is user-resizable by dragging its left edge (the
  existing 3 px shadow strip becomes the handle), range 360..720 px (at most
  the window minus 2*space6), default 456, remembered in `QSettings`
  (`insertPanel/width`). At 360 px (the minimum) nothing overlaps (4 columns
  of 88). The panel still scrolls vertically; never horizontally.
- Out of scope: custom faceplates (own plans), meters, graphs (the graphs
  part of the panel is untouched), keyboard-navigation rework, touch.

Acceptance: section 7 tests pass for every descriptor of the catalog at 360
and 720 px; the delay's note values are drop-downs; the Insert panel scene of
the delay has no intersecting cells.

## 2. Design  (visual-designer)

A short spec in the PR description (no committed images; screenshots are not
committed): cell anatomy (name 11 px, control, readout 11 px tabular), the
segmented control, the drop-down and its popup, the section header chevron,
the resize handle (cursor, hover tint). Tokens only from `Theme`; new tokens
`insertCellMin` (88), `insertCellMax` (132), `insertPanelMinWidth` (360),
`insertPanelMaxWidth` (720) in `ui/qt/src/theme.h`.
Deliverables: spec text in the PR; no asset files.
Acceptance: uses existing `Theme` colours and fonts; passes the section 7
geometry tests (the spec is the same numbers).

## 3. Contracts and integrations  (architect + ui-engineer)

No wire change. `ParamInfo` already carries `steps`, `labels` and
`control` ("knob", "fader", "toggle", "choices"). The UI decides segmented
versus drop-down from `steps` and the label widths; the descriptor does not.

- Panel model addition (UI-internal, `insert_model`): each panel param entry
  also exposes `choiceStyle` = "segmented" | "dropdown", computed in C++ in a
  small pure function `choose_choice_style(labels, steps)` (new
  `ui/qt/src/panel_layout.h/.cpp`: `steps <= 6 && total label chars <= 30`
  gives segmented). Pure and unit-testable, no QML heuristics.
- Optional hint for later, NOT in this plan: `"cols": N` in descriptor hints
  for a custom span. Out of scope: no contracts PR needed, so no first PR.
- ADR: reserved **ADR-0304** (proposed number; the coordinator confirms when it
  launches the agent): "Generic panel layout: cells from content, column
  grid, drop-down above 6 choices, resizable remembered width". It travels
  with the code, in the same PR.
Reserved numbers: ADR-0304; protocol N/A; format N/A.
Acceptance: `choose_choice_style` unit test (section 7); ADR in the PR.

## 4. DAW core  (rt-engineer)
N/A - UI-only; the engine, the model and the audio path are untouched.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A for code. Audit result (the plan's deliverable, applied by the UI
slice): the generic panel serves all 36 native plug-ins in `plugins/native/*`
(amp, ampcab, cab, chorus, compressor, deesser, delay, eq, fet, gate,
imager, limiter, mastering, mixbus, models, opto, passiveeq, phaser, reverb,
saturator, tape, transformer, transient, tremolo, tube, tuner, utility,
varimu, vocal_balance, multiband, measure and the rest). Which still need a
custom layout after this plan:

| Plug-in | Layout after this plan |
|---|---|
| multiband | its own plan `ui.multiband_design.md` (band strip, crossover strip, colours) replaces the generic section loop for this one kind; it must build on this plan's cell, drop-down and width primitives (below) and not re-implement them |
| eq, passiveeq | generic panel for the knobs; graph nodes already in `InsertShapeGraphs.qml`; no custom layout |
| tuner | its own display (pitch panel, `test_pitch_panel_entry`); generic panel only for its few parameters |
| measure | read-only meters (`ui.meter_notation`); no layout work here |
| all others | generic panel only |

Acceptance: the list above is checked by the section 7 catalog test (every
kind passes, none is listed as an exception).

## 6. UI  (ui-engineer)

New and changed files (each under ~500 lines; `InsertPanel.qml` is already
404, so it is **split first**, in the same PR but its own commit, no logic
change, per `code-structure.md`):

- `ui/qt/qml/InsertPanel.qml`: keeps the frame, header, fault box, resize
  handle; the section loop moves out.
- `ui/qt/qml/InsertParamSection.qml` (new): header with chevron + a
  `GridLayout`-based body. `columns` from width / `cellMin`.
- `ui/qt/qml/InsertParamCell.qml` (new): one cell, `implicitHeight` from
  content, name wraps (max 2 lines) with tooltip, readout never elided.
- `ui/qt/qml/ChoiceDropDown.qml`, `ui/qt/qml/ChoiceSegments.qml` (new): the
  two choice controls, same signals (`paramStep(key, index)`, Alt-click
  reset kept).
- `ui/qt/src/panel_layout.h/.cpp` (new): `choose_choice_style`, the
  `QSettings` keys (width, collapsed sections) behind a small interface so
  tests use a fake.
- `ui/qt/src/theme.h`: the four tokens.
- `objectName`s stay (`param_<key>`, `knob_`, `toggle_`, `choice_<key>_<i>`
  for segmented; `choicebox_<key>` for the drop-down) so existing tests keep
  passing; tests that clicked `choice_note_l_5` are updated to the drop-down.
Acceptance: `ctest -R "ui_insert|ui_plugin_panel"` passes; no QML file past
500 lines; no intersecting cells (section 7).

## 7. Tests  (tester)  - screenshot-free

New `ui/qt/tests/test_insert_panel_layout.cpp`, ctest `ui_insert_panel_layout`,
label `ui` (wired in `ui/qt/CMakeLists.txt` next to `ui_plugin_panel_meters`,
line ~832). It loads `InsertPanel.qml` in a `QQuickView` with the fake engine
and a catalog built from **every native descriptor** (a test list generated
from `plugins/native/*/` descriptors: the test reads each plug-in's
`descriptor.json` + params through the same loader the app uses; a new
plug-in joins automatically). For each descriptor, at panel widths 360 and
720 px (offscreen platform, no wall-clock waits; wait on `panelChanged`):

1. **No intersection.** Collect every item named `param_*`, section headers
   and graph blocks, `mapToItem` to the panel root; assert no pair of their
   rectangles intersects (touching edges allowed), and each lies inside its
   section.
2. **No clipping.** For every `Text` in a cell: `truncated == false`, or it
   is the elided name and has a tooltip with the full text; for every readout
   `Text`, `contentWidth <= width` and `truncated == false`; every cell
   rectangle lies inside the panel's content width (no horizontal scroll,
   `flick.contentWidth <= flick.width`).
3. **Content-sized height.** Each cell `height >= childrenRect.height`
   (guards the root cause: fixed heights).
4. **Choice style.** Pure test of `choose_choice_style` (5 labels -> segmented;
   18 -> drop-down; 6 long labels -> drop-down); the delay's `note_l` is a
   drop-down and picking an entry sends `paramStep`.
5. **Width + sections.** Resizing the handle clamps to 360..720 and persists
   through the fake settings; collapsing a section hides its cells and
   survives re-opening.
6. **Regression for the screenshot**: the delay descriptor at 456 px and 360
   px passes 1-3 (the case that failed).

Labels: `ui`. Local-ci context: `sonora-ui` (`tools/local-ci.sh --dry-run` is
run by the implementer and pasted in the PR). Suite time must stay under
about 60 s; the catalog loop reuses one `QQuickView` per width.
Acceptance: `tools/build-slot.sh --detach tools/micro-build.sh --image ui
--no-rtsan` then `tools/build-wait.sh`; the test prints PASS for every
descriptor and width. Verified to fail on current main (the delay, 456 px,
test 1).

## 8. QA  (tester)
Scenarios (offscreen scene plus the owner's own session, hand check by the
owner; screenshots not committed): delay mono panel at default, minimum and
a wide width; compressor and EQ (many knobs); mixbus and mastering (many
choices); a drop-down changed by mouse, wheel and keys; a section collapsed,
panel closed and reopened; panel width dragged, app restarted; a faulted
plug-in (controls visible, disabled, no overlap with the fault box).

## 9. Quality checks
No sanitizer or RT work (UI thread only, nothing on the audio path); TSan
and RTSan N/A. Performance: the panel builds in one frame for the largest
descriptor (mastering); no `Repeater` of buttons for an 18-value enum any
more (fewer items). Modularity: the split above; code-reviewer checks that
QML makes no layout decision that the pure C++ function owns. Docs: the
ADR, `.claude/context/ui.md` trap line ("a cell never has a constant
height").

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md` (no wall-clock
waits), `gates-and-checks.md` (no test or check loosened to pass),
`design-faceplates.md` (own names, no brand).

## 11. Dependencies and order

Merge order across the UI work on this panel (all touch `InsertPanel.qml`
and its section loop, so they serialise):

1. #1040 and #1041 are already in main (graphs, titles, scanner).
2. **`ui.insert_panel_layout` (this plan) lands first**: it splits
   `InsertPanel.qml` and creates the cell / section / drop-down primitives.
3. `ui.multiband_design` then rebases onto it: its band strip is a new
   component beside `InsertParamSection.qml` (its section loop override for
   the `multiband` kind) and reuses `InsertParamCell`; its tests add the
   multiband descriptor's band geometry to the same catalog test. If
   multiband's UI slice is ready first, it rebases onto this one; nothing in
   it needs the generic loop to change except the hook below.
4. `ui.meter_notation` (UI slices U1..U4) lands last: it edits
   `InsertTelemetry.qml` and the meters' labels; it must pass this plan's
   geometry test (its meters are blocks the intersection test already
   covers).
Hook for 3: `InsertPanel.qml` asks `panelLayoutFor(kind)`; default
`InsertParamSection`, multiband supplies its own component.

One feature, one PR (grouped by context: all `sonora-ui`):

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S0 split `InsertPanel.qml`, no logic change | ui-engineer | M | med | sonnet | feat/ipl-split | main | `InsertPanel.qml`, new section/cell QML |
| S1 pure layout logic + settings seam + theme tokens + ADR | ui-engineer | S | med | sonnet | feat/ipl-logic | main | `panel_layout.*`, `theme.h`, ADR-0304 |
| S2 cell + column grid + wrap/tooltip (needs S0, S1) | ui-engineer | M | med | sonnet | feat/ipl-grid | S0 | `InsertParamCell.qml`, `InsertParamSection.qml` |
| S3 drop-down and segmented controls | ui-engineer | M | med | sonnet | feat/ipl-choice | S1 | `ChoiceDropDown.qml`, `ChoiceSegments.qml` |
| S4 resizable remembered width + collapsible sections | ui-engineer | M | med | sonnet | feat/ipl-resize | S2 | `InsertPanel.qml`, section QML |
| T geometry tests over the catalog | tester | M | low | sonnet | feat/ipl-tests | S1 | `test_insert_panel_layout.cpp`, `ui/qt/CMakeLists.txt` |

No slice is high: one screen, no contract, no RT. S0 is mechanical but kept
at sonnet because it touches the 404-line file everything else builds on.
Integrator: ui-engineer owning S2 (merges S0, S1, S3, S4, T into
`feat/insert-panel-layout`). Reviewer: code-reviewer (sonnet).
Single PR title: `ui: Insert panel layout system - cells from content, drop-downs above 6 choices, resizable panel (ui.insert_panel_layout)`

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Drop-down or a scrollable segmented control for > 6 choices | Drop-down; the popup lists all values at once and is keyboard and wheel driven |
| Threshold between segmented and drop-down | `steps <= 6` and total label chars <= 30; one constant in `panel_layout.cpp` |
| Collapsed state scope | Per plug-in kind and section name, in `QSettings` |
| Panel width range | 360..720, default 456, remembered globally |
| Descriptor hint for span or advanced sections | Not now; add when a plug-in asks (a contract change of its own) |
| Does the test enumerate native descriptors at build time or use a fixed list | Reads `plugins/native/*/descriptor.json` via the loader; a new plug-in is covered with no edit. Unverified: that every plug-in has a `descriptor.json` (some derive params from `ParamInfo` only); the test falls back to the plug-in's registered params, the implementer confirms the count equals 36 |
| Is the cause really the fixed 36 px cell | Read from code, not measured. Measurement that settles it: the new test 1 and 3 failing on main for the delay before the fix, passing after (the researcher need not be involved: no PipeWire or disk assumption here) |
| Windows/Qt font metrics differ from Linux | Tests use `Theme` fonts bundled in `ui/qt/tests/fonts`; clipping asserted with margin 2 px |

## 13. Done =
- [ ] no contract PR needed (section 3): ADR-0304 travels with the code
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
