# Plan: ui.track_context_menu - the Track menu acts on every selected track

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-19

Owner request (2026-11-19): "Seleciono 2 tracks e clico com o botao direito:
deveria aparecer Group, Hide, as acoes que posso fazer com essas 2 tracks,
Bounce..."

## 0. What exists on main (checked 2026-11-19, origin/main 784de012b)

- Right-click on a track name (`ui/qt/qml/TrackHeader.qml`, `trackNameArea`
  MouseArea) selects the track only if it is not already selected, then emits
  `trackMenuRequested`; `CompactToolbar.qml` `trackMenuButton` opens the same
  menu. The menu is the `trackMenu` Rectangle inline in `ui/qt/qml/Main.qml`
  (lines ~1419-1520; Main.qml is 2663 lines).
- Items today: New, Duplicate, [Combine to Stereo / Split to Mono], Delete,
  Rename, Colour, Group, Move Up, Move Down, Freeze, Commit, Unfreeze,
  Process Selection, Process Selection With. No Hide, Show All, Mute, Solo,
  Arm, Bounce. No sign of how many tracks it acts on.
- Selection-aware today: `track.delete` (whole selection when asked on its
  first track), `track.colour` with a palette argument (selection range),
  `group.new` (selected tracks), combine/split (selection).
- Single-track today: `track.duplicate`, `track.hide` (TrackViewModel::hide,
  one index), `track.toggle_mute/solo/arm`, `track.rename`,
  `track.move_up/down`, freeze/commit/process (render in place on one track).
- Bounce: `BounceWindow.qml` already has a Tracks source with the selected
  tracks pre-ticked (ADR-0263); only the menu entry is missing.
- Not done: no BACKLOG line names a track context menu for multi-selection
  (grep "context menu", "right-click"); `git log origin/main -i
  --grep='context menu'` finds nothing for it.

## 1. Goal and user experience  (architect)

Decision: change the existing Track menu, not a second menu. One menu, two
openers (right-click, toolbar button), so the key map, the menu bar and the
scenes keep one set of object names. Pro Tools does the same: the track name
menu acts on every selected track.

Flow: select 2+ tracks (click, Shift/Ctrl click), right-click one of their
names. The selection is kept (right-click on a selected track never narrows
it; on an unselected track it selects that one, as today). The menu opens with
a first line "2 tracks selected" (or the track name for one) and:

| Item (our label) | Command | 1 track | 2+ tracks | Acts on |
|---|---|---|---|---|
| New... | track.new | on | on | - |
| Duplicate | track.duplicate | on | on | every selected, copies placed after the last one |
| Combine to Stereo / Split to Mono | existing | as today | as today | selection (ADR-0279) |
| Delete | track.delete | on | on | every selected (one confirm) |
| Rename... | track.rename | on | off | clicked track |
| Colour... | track.colour | on | on | every selected |
| Group... | group.new | off | on | every selected (ADR-0041) |
| Hide | track.hide | on | on | every selected; armed ones stay, one held message naming them |
| Show All Tracks | track.show_all | on when any hidden | same | all |
| Mute / Solo / Record Arm | track.toggle_mute/solo/arm | on | on | every selected; target state = NOT(clicked track's state), all set to it (Pro Tools rule, no mixed flip) |
| Move Up / Move Down | track.move_up/down | on | off | clicked track (drag moves several) |
| Bounce Tracks... | window.bounce, argument `tracks` | on | on | opens Bounce with source Tracks, selection pre-ticked |
| Freeze / Commit / Unfreeze | existing | as today | off, note "one track at a time" | clicked track |
| Process Selection (With) | existing | as today | off | clicked track |

Out of scope: multi-track freeze/commit (engine renders one track per job),
Make Inactive, Import into session after bounce (BACKLOG #890), keymap changes.

Acceptance: with 2 tracks selected, right-click shows the header "2 tracks
selected", Hide hides both, Mute mutes both, Group opens the group dialog with
both, Bounce Tracks opens Bounce with both ticked; Rename, Move, Freeze are
disabled.

## 2. Design  (visual-designer)

N/A - reuses the existing menu's row, separator and note styles (Theme);
the header line is the existing `note` row type.

## 3. Contracts and integrations  (architect + owner engineer)

N/A - no wire, engine, session-format or contracts/ change. All commands are
UI-local or already on the wire per track. No ADR: this applies ADR-0041 and
ADR-0263 and the delete precedent; recorded here.
Rule decided for every selection-aware handler: with no explicit target, or
a target inside the selection, the command acts on `selectedTracks`
(non-contiguous list, `edit_track_selection.cpp`); an explicit target outside
the selection acts on that track only. One rule, one helper:
`ui/qt/src/track_selection_targets.{h,cpp}` `targets_for(ctx, selection)`.
Reserved numbers: none.

## 4. DAW core  (rt-engineer)

N/A - no engine change; mute/solo/arm already go per track over the wire.

## 5. Plugins, DSP, host

N/A.

## 6. UI  (ui-engineer)

Slice A (refactor, own commit first): move `trackMenu` (and
`processWithMenu`) out of Main.qml into `ui/qt/qml/TrackMenu.qml`, same
object names, no behaviour change. Main.qml shrinks; it is far past 500 lines.

Slice B (handlers): `track_selection_targets.{h,cpp}` plus use in
`track.duplicate`, `track.hide` (track_view_model.cpp), `track.toggle_mute`,
`track.toggle_solo` (session_model_commands_edit.cpp), `track.toggle_arm`
(shell_model.cpp path), `track.colour` (switch from range to list). One undo
step per command where the model has undo (duplicate, colour); mute/solo/arm
set an absolute state per track. Hide of armed tracks: hide the rest, hold one
message.

Slice C (menu): items and enabling of the table in section 1 in
`TrackMenu.qml`, header note row, `window.bounce` with argument `tracks`
preselecting the Tracks source in `BounceWindow.qml` (only when
`shell.bounceSourceAvailable`; otherwise the item is off with note "this
engine bounces the mix only").

Acceptance: section 7 tests pass; `TrackHeader.qml` right-click keeps a
multi-selection (already the case; covered by a test).

## 7. Tests  (tester)

Qt offscreen tests modelled on `ui/qt/tests/test_comping_make_main.cpp`, label
of the ui module (wire in the root CMakeLists label function):
- `ui/qt/tests/test_track_menu_multi.cpp`: select tracks 0 and 2, right-click
  `trackNameArea2`; assert selection still 2 tracks, `trackMenu` visible,
  header text, enabled state of each object name for 2 and for 1 track.
- `ui/qt/tests/test_track_selection_commands.cpp`: hide/mute/solo/duplicate/
  colour on a 2-track non-contiguous selection with the fake backend; mixed
  mute states resolve to all muted; explicit target outside selection acts
  alone; an armed track is kept visible with one message.
- Bounce: `window.bounce tracks` opens Bounce with sourceKind "tracks" and
  both ids.
No wall-clock waits. Command: `tools/micro-build.sh` (reaches ui/qt targets).

## 8. QA  (tester)

Native run: 2 and 3 tracks (contiguous and Ctrl-picked), right-click each
item; undo after Duplicate and Colour; Hide with one armed; Bounce Tracks
makes one file per track. Toolbar button gives the same menu.

## 9. Quality checks

No RT path touched; no sanitizer beyond the gate. TrackMenu.qml under ~500
lines; Main.qml shrinks. Review focus: one targeting rule everywhere, no
handler left single-track that the menu shows as selection-wide. Docs: the
user manual's Track menu section (`docs/`) names the multi-track behaviour.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `.claude/context/ui.md`. Refactor and feature in
separate commits.

## 11. Dependencies and order

No contract PR. A -> (B, C in parallel) -> integrator -> one PR.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A extract TrackMenu.qml | refactor-engineer | M | low | sonnet | feat/track-context-menu-a | origin/main | Main.qml, TrackMenu.qml, qrc/CMake |
| B selection targets in handlers | ui-engineer | M | med | sonnet | feat/track-context-menu-b | A | track_selection_targets.*, track_view_model.cpp, session_model_commands_{track,edit}.cpp, shell_model.cpp |
| C menu items + Bounce preselect | ui-engineer | M | med | sonnet | feat/track-context-menu-c | A | TrackMenu.qml, BounceWindow.qml |
| T tests | tester | M | med | sonnet | feat/track-context-menu-t | A | ui/qt/tests/test_track_menu_multi.cpp, test_track_selection_commands.cpp, CMakeLists |

Integrator: ui-engineer of slice B.
Single PR title: "ui: the Track menu acts on every selected track (Hide, Mute/Solo/Arm, Group, Bounce Tracks)"

Delivery grouping: one PR, ui context only, one micro-build gate.

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| New menu or existing Track menu? | Existing, extracted to TrackMenu.qml |
| Mixed mute/solo/arm states | All set to the opposite of the clicked track |
| Freeze/Commit for 2+ | Off with a note; multi-render is a separate item |
| Rename for 2+ | Off (Pro Tools renames one at a time) |
| Move Up/Down for 2+ | Off; drag moves several |
| Selection range vs non-contiguous list | Use `selectedTracks` list for every command |
| Hide when some are armed | Hide the others, hold one message naming the kept ones |
| Duplicate placement | Copies after the last selected track, in order |
| Engine without bounce sources | Bounce Tracks off with a note |

## 13. Done =
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
