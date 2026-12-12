# Plan: editing-copy-move-trim - copy/move clips and tracks, trim tool and tool sub-modes

Status: approved   (default for every open question taken, section 12)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-12
Owner report 2026-12-12 (pt): "precisamos melhorar a edicao: copiar, mover
pistas, trim... a funcao de marcar as 3 opcoes trim e etc igual tem no Pro
Tools nao funciona".
New ADRs: 0375 (PR A, region and track moves) and 0376 (PR B, tool sub-modes);
renumbered 2026-12-12 by the coordinator: the two PRs merge separately, so each
carries its own ADR instead of PR B amending PR A's.
Read against the local checkout; origin/main also holds ADR-0368 (#1313, range
move/copy to another track), whose code is not in this checkout, so its files
are cited from its plan `planning/plans/move-range-to-track.md`. The
implementer rebases first and re-greps every file:line below.

## 0. Diagnosis (confirmed = read in code, suspected = needs a run)

### 0.1 Reading of "the 3 options"
Three candidates, most likely first:
1. Pro Tools' Trim tool popup: Standard, TCE (Time Compression Expansion),
   Loop. MOST LIKELY: the owner says "trim e etc", "as 3 opcoes". Confirmed
   gap: no such popup exists (0.3).
2. The Grabber's three options (Time, Separation, Object). Same root cause as 1
   (tools have no sub-mode at all), so the same mechanism fixes both.
3. The four edit modes (Shuffle, Slip, Spot, Grid): four, not three, and they
   WORK (F1-F4, alt+1..4, `edit.mode.*` in `keymaps/protools.json:65-81`,
   `CompactToolbar.qml:286`). The three Smart Tool zones: work
   (`edit_gestures.cpp:80-90` maps edge/body/fade/loop-handle zones).
How to tell: if clicking the Trim button shows no popup/list of Standard/TCE/
Loop, it is 1 (that is the case today). Default: plan 1 and 2 together as one
mechanism (tool sub-modes); 3 needs no work, only a regression test (7).

### 0.2 Copy and move of clips, regions, ranges
- Region move: `Drag::Kind::Move` (`edit_gestures.cpp:85,90,183,284`);
  `resolve_move` (`edit_controller.cpp:132`) builds a `MoveRegion` that carries
  only `{playlist, region, position}` (`operations.h:127`). CONFIRMED: a region
  drag is horizontal only; it can never change track, and `press()` takes no
  modifier, so there is no Ctrl/Option-drag copy. Dragging a clip to another
  track is the commonest edit gesture and does not exist.
- Range move/copy to another track: on main by #1313 (ADR-0368). Not rebuilt.
  Its gesture is range-only; whole-region drag is out of its scope (its plan,
  section 0).
- Duplicate: `edit.duplicate` (`ctrl+d`, keymap:120), `EditController::duplicate`
  (`edit_controller.h:490`) places a copy straight after the selection. Exists.
  Repeat dialog exists. Nudge: `nudge.forward/back` (keymap:111-112) exist and
  ADR-0363 nudges ranges.
- Copy/paste of a region to another track: Cut/Copy/Paste exist
  (`edit_clipboard_ops.cpp`), paste lands on the selected track. SUSPECTED
  (ADR-0368 plan 0, item 2): selecting another track clears the range, so the
  time is lost. Re-check after #1313 and cover it with the test of 7.
- Tool Grab with Ctrl/Alt: none. Smart body drag: same gap.

### 0.3 Trim tool and sub-modes
- `enum class Tool { Smart, Trim, Select, Grab, Pencil, Zoomer, Scrubber }`
  (`edit_controller.h:51`), `tool_name`, `set_tool`, `next_tool`
  (`edit_controller.cpp:374`; cycle goes Smart..Pencil, so Escape never reaches
  Zoomer/Scrubber: SUSPECTED, check against Pro Tools' Escape cycle and keep or
  document). Commands `tool.smart/zoom/trim/select/grab/scrub/pencil/next`
  (`command.h:331-347`, handlers `session_model_commands.cpp:84-93`), keymap
  F5-F10, ctrl+1..7, Escape. Toolbar: seven `ToolIconButton`
  (`CompactToolbar.qml:301`), one command each, no popup.
- CONFIRMED: there is no sub-mode state anywhere: no `TrimMode`, `GrabMode`,
  no command, key, QML list or controller field. The Trim tool
  (`edit_gestures.cpp:92-98`) is Standard only: it picks the nearer edge of the
  region under the cursor and does `TrimStart/TrimEnd` via `resolve_trim`
  (overwrites neighbours, Shuffle ripples through `shuffle_limit_trim`).
  This is what "does not work" means: the feature is absent, not broken.
- Parts that exist to build TCE and Loop on:
  - TCE: `ui/tce` (`TceDialog::apply`, `tce_ratio.h`, ADR-0175) sends
    `elastic ratio R ALGO` for the selected region, limited by the elastic
    bounds. No drag gesture calls it.
  - Loop: `Drag::Kind::Loop`, `HitZone::LoopHandle`, `loop_clip(count)`,
    `unloop_clip` (ADR-0098 4a) work, reachable only with the Smart Tool on a
    selected clip's bottom-right corner.
- Grabber Time (today's behaviour), Separation (`edit_separate.cpp` exists as
  the separate-region operation, no Grabber drag), Object (select several
  regions, drag them as a group; `edit_clip_groups.cpp` suggests the pieces):
  only Time exists as a tool behaviour.
- Tests: `ui/qt/tests/test_edit.cpp` (trim, move), `test_compact_toolbar.cpp`,
  `ui/keymap/tests/test_keymap_coverage.cpp:54-66`. None covers a sub-mode.

### 0.4 Moving whole tracks
- Exists: `ReorderTracks` op (`operations.h:335`), `EditController::move_tracks`
  / `dropped_order` (`edit_controller.h:356`), `SessionModel::dropTracks`
  (`session_model_track_groups.cpp:42`), `track.move_up/down`
  (`command.h:211-212`, keymap:400-405), header drag in `TrackHeader.qml:62-85`
  (6 px threshold, drop line from `dropRow`) and in `MixWindow.qml:288`. Model
  tests: `test_track_selection.cpp:130-141`.
- Not tested: the QML drag itself (offscreen), edit and mixer staying in step
  (ADR-0297 shared visibility), hidden tracks and groups in `dropRow`, drag
  past the first/last row, auto-scroll while dragging in a long session.
  SUSPECTED weak spots, not confirmed; the first task of slice A3 is a run
  that either confirms a bug or closes it with tests.
- Missing: Pro Tools copies tracks by dragging with Option held? NO: it does not
  (Duplicate Track is a menu item). `track.duplicate` exists
  (`keymap:356`). So track copy needs no work; do not invent it.

## 1. Goal and user experience  (architect)
PR A "Clip and track moves":
1. With the Grabber, or the Smart Tool body, drag a region up or down onto
   another track: it lands there, same start unless the drag also moved it in
   time; Shift constrains to vertical only (Pro Tools' Shift-drag), a held
   notice names the refusal (mono onto stereo, MIDI onto audio, locked track).
2. Ctrl-drag (Option on mac layouts; both bound, Alt on this keymap's
   convention) copies: the original stays, a copy is dropped; cursor shows `+`.
3. Moving a region to a track keeps selection on the moved region. One undo step.
4. Track reorder: drag in the edit and mix windows works and is covered; fixes
   for whatever the run in 0.4 finds.
PR B "Tool sub-modes":
5. Trim button (and Grab) open a small popup on click-and-hold or right-click
   of the button, and a second press of the key cycles: Trim = Standard, TCE,
   Loop; Grab = Time, Separation, Object. Pro Tools behaviour: F6 again cycles.
6. Trim Standard: today's behaviour. Trim TCE: dragging an edge changes the
   region's length by elastic ratio (audio stretched, not cut); refused with a
   held notice outside the elastic limits (`tce_ratio.h`). Trim Loop: dragging
   a region's right edge past its end loops it (`loop_clip`), dragging back
   unloops; one undo step.
7. Grab Time: today. Separation: drag over a region's span makes a range and
   on release separates it (cut out, moves with the drag) as Pro Tools'
   Separation Grabber does. Object: click selects several regions on different
   tracks across non-contiguous clicks (Shift) and drags them together.
8. The active sub-mode shows on the button (glyph variation + tooltip) and in
   the status line; it persists with the session's UI state like the tool.
Out of scope: Grabber Separation across tracks with automation; the Pencil
sub-modes; Scrubber/Zoomer options; a track-copy drag.
Acceptance: the offscreen tests of 7; each gesture one undo step.

## 2. Design  (visual-designer)
Popup under the tool button (list of 3, current checked), glyphs for the two
tools' sub-modes, cursor `+` for copy. Spec only, no screenshots committed.
Deliverables: `docs/design/tool-submodes.md` (short). Acceptance: names are
ours (no brand); layout follows the existing ToolbarDropdown.

## 3. Contracts and integrations  (architect + owner engineer)
Contract slice C, merged FIRST as its own small PR (per CLAUDE.md), carrying
ADR-0375, then A and B build on it. It is small and has a fake and a test.
- `MoveRegion` gains no field; instead a new op in a NEW header
  `common/model/include/sonora/model/region_to_track.h` (do not grow the
  `Operation` variant lightly; it is the known compile-time trap, so add it as
  one member only): `MoveRegionToTrack { Id from_playlist, Id region,
  Id to_playlist, Frames position, bool copy, Id new_region_id, Id
  split_right_id }`. Semantics: removes from `from_playlist` (unless `copy`),
  places on `to_playlist` overwriting beneath, same rules as `MoveRegion`
  (split_right, fades/crossfade at the edges); invertible; replication
  codec (`op_codec`) and SSP schema entry. Reuse what `plan_range_shift` /
  ADR-0368's cross-track placer already does; if #1313 already added a
  cross-track op, REUSE it and drop this one (the implementer decides after
  rebase and writes the choice in ADR-0375; default: reuse).
- UI-only (no wire): `enum class TrimMode { Standard, Tce, Loop }`,
  `enum class GrabMode { Time, Separation, Object }` in a new
  `ui/qt/src/tool_modes.h`, with `tool_mode_name`, `next_mode`.
- Commands (`command.h`, Interface domain): `tool.trim.standard`,
  `tool.trim.tce`, `tool.trim.loop`, `tool.grab.time`, `tool.grab.separation`,
  `tool.grab.object`, `tool.mode.next` (cycles the sub-mode of the current
  tool; the same tool key pressed twice calls it). Keymap: protools.json F6 and
  F8 twice call `tool.mode.next` (rule in the dispatcher, not two chords);
  logic.json gets none (no equivalent; say so in a comment).
- Session UI state: add the two sub-modes to the UI-state block that stores the
  tool (same place as `tool_`); a missing key loads as the first value
  (backwards compatible, no format bump).
Reserved numbers: ADR 0375; protocol version: none unless MoveRegionToTrack is
a new wire op, in which case the coordinator reserves the next version when it
launches slice C (ask; default: reuse ADR-0368's op, no bump).
Acceptance: model apply/invert test with a fake playlist pair; codec
round-trip; `tools/pre-pr.sh` clean.

## 4. DAW core  (rt-engineer)
N/A for the audio path: all changes are model/UI-thread; engine playback
reads the playlists as before. TCE and Loop reuse the existing elastic and
loop operations; no new RT code. Constraint: nothing here may run in
`Session::process()`.

## 5. Plugins, DSP, host
N/A - no processor. TCE stretch uses the existing elastic engine (ADR-0175).

## 6. UI  (ui-engineer)
Slice A (needs C): `press()` gets `Modifiers`; `Drag::track_target`;
`resolve_move` becomes `resolve_move_to` (returns `MoveRegion` or
`MoveRegionToTrack`); preview draws the ghost on the target lane; Shift locks
axis; Ctrl copies; refusals through `held`. New file `edit_region_drag.cpp`
(do NOT grow `edit_gestures.cpp`, already large). Reorder fixes per 0.4.
Slice B (needs C): `tool_modes.h`, controller state `trim_mode_`, `grab_mode_`,
branch in `press()`/`move()`/`release()` moved to `edit_trim_modes.cpp` and
`edit_grab_modes.cpp`; Trim Standard stays in `edit_gestures.cpp`;
`CompactToolbar.qml` popup (reuse `ToolbarDropdown`); handlers in
`session_model_commands.cpp`; keymap dispatcher rule.
Acceptance: section 7.

## 7. Tests  (tester)
Labels per module (ADR-0007 sec. 7); no wall-clock waits.
- model (`common/model/tests/test_region_to_track.cpp`): move, copy, overwrite
  beneath, split_right, mono/stereo and MIDI refusals, undo restores both
  playlists, replication round-trip.
- UI controller (`ui/qt/tests/test_edit_region_drag.cpp`): drag to another
  track, Shift vertical-only, Ctrl copy, refusal notice, Shuffle/Spot modes,
  one undo step.
- UI (`test_tool_submodes.cpp`): each of the 7 commands sets the mode;
  `tool.mode.next` cycles; Trim Standard unchanged (regression of the existing
  trim tests); TCE trim sends the expected `elastic ratio`, refused outside
  limits; Loop trim calls `loop_clip`/`unloop_clip`; Grab Separation produces
  the separated pieces; Object moves several regions in one compound; sub-mode
  persists and loads missing as the first.
- offscreen QML (`test_compact_toolbar.cpp` extended): popup shows 3 entries
  for Trim and Grab, picking sets the command, button shows the mode.
- `test_track_reorder_drag.cpp`: offscreen header drag in edit and mixer,
  hidden tracks, first/last row, groups.
- keymap coverage rows for F6/F8 twice and the 7 new commands; edit modes
  F1-F4 regression row.
Acceptance: `tools/micro-build.sh` targets reached pass; commands and output in
the PR.

## 8. QA  (tester)
Drag a clip from track 1 to 3 (position kept), Ctrl-drag copy, undo each,
reorder 4 tracks in edit and mixer and see both in step, Trim Standard / TCE
(length 0.5x and 2x, outside limit) / Loop, Grab Separation and Object,
sub-mode survives a save/load, F6 F6 F6 cycle.

## 9. Quality checks
No RT path touched, so RTSan not needed; ASan/TSan in nightly. Files under
~500 lines: `edit_gestures.cpp` and `edit_controller.h` are large, so new code
goes in the new files above; if a change touches them it extracts first (own
commit, no behaviour change). Code-reviewer focus: the `Operation` variant
growth, undo atomicity across two playlists, Shuffle ripple interaction.
Docs: user page for Edit tools, keymap table, ADR-0375.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md` (own names: popup entries are
"Standard", "Stretch", "Loop", "Time", "Separate", "Object"; no brand).

## 11. Dependencies and order
Two PRs, because the owner wants one PR per feature and these are two features
with different code and different tests: PR A (region and track moves) touches
the model op and the drag controller; PR B (tool sub-modes) touches the tool
state, toolbar and keymap. Merged into one they would carry a model op, two
gesture families and a keymap change, a diff wide enough to wait on every CI
context; split they pay one context's gate each. Contract C is NOT a third PR:
ADR-0375 and the model op travel inside PR A (it is the first commit), and PR B
starts from main after A lands (B needs only the UI-only enums, which it owns).
Order: A, then B. Exception: if #1313 already has the cross-track op, no model
change, and A and B can run in parallel.
| Slice | Agent | Diff | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A1 ADR-0375 + model op + codec + test | rt-engineer | M | high (contract, model, replication) | opus | feat/etr-model | main | model/region_to_track.h, op_codec, tests |
| A2 region drag to track, Shift, Ctrl copy, preview | ui-engineer | L | med | sonnet | feat/etr-drag | A1 | edit_region_drag.cpp, edit_gestures.cpp, edit_controller.h |
| A3 track-reorder run, fixes and drag tests | ui-engineer | M | med | sonnet | feat/etr-reorder | main | TrackHeader.qml, MixWindow.qml, tests |
| A4 tests of 7 for A | tester | M | low | sonnet | feat/etr-tests-a | A2 | tests |
| B1 sub-mode state, commands, keymap, persistence | ui-engineer | M | med | sonnet | feat/etr-modes | main | tool_modes.h, command.h, keymap, session_model_commands.cpp |
| B2 Trim TCE and Loop | ui-engineer | L | med | sonnet | feat/etr-trim | B1 | edit_trim_modes.cpp, ui/tce |
| B3 Grab Separation and Object | ui-engineer | L | med | sonnet | feat/etr-grab | B1 | edit_grab_modes.cpp, edit_separate.cpp |
| B4 toolbar popup + design spec | visual-designer then ui-engineer | S/M | low | haiku (spec) / sonnet | feat/etr-popup | B1 | CompactToolbar.qml, docs/design |
| B5 tests of 7 for B | tester | M | low | sonnet | feat/etr-tests-b | B2,B3,B4 | tests |
Integrator: one named per PR (A, B).
PR titles: "Move and copy regions to another track, track drag covered (ADR-0375)";
"Trim and Grabber sub-modes: Standard/TCE/Loop, Time/Separation/Object".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Which "3 options" did the owner mean | Trim popup (Standard, TCE, Loop) plus Grab (Time, Separation, Object); edit modes and Smart zones already work; confirm with the owner on the first demo, cost of being wrong is low (mechanism is shared) |
| Does #1313 already add a cross-track move op | Rebase first; reuse it, drop MoveRegionToTrack |
| Ctrl or Alt for copy | Ctrl-drag (Pro Tools Windows); Alt on the Mac-style layout; show `+` cursor |
| Is the track drag really broken | Unknown until the A3 run; default: tests plus the fixes it finds; if nothing is broken, report it and ask the owner what failed |
| Drop on a MIDI/instrument/different channel-count track | Refuse with a held notice, no conversion |
| TCE trim algorithm | The one TceDialog uses by default; ratio limits from `tce_ratio.h` |
| Grab Object with regions on several tracks, one is locked | Whole gesture refused, nothing moves |
| Escape cycle excludes Zoomer/Scrubber | Keep (matches Pro Tools' cycle of the main tools), add a test documenting it |
| Researcher measurement | None needed; the owner's exact complaint is the only unverified input |

## 13. Done =
- [ ] ADR-0375 and model op (or reuse note) merged inside PR A
- [ ] every slice merged into its feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PRs)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
