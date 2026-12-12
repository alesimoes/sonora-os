# Plan: move-range-to-track - move or copy a time range to another track at the same time

Status: approved   (default for every open question taken, section 12)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-12
Owner request 2026-12-12: "I cannot move a piece of a track to another track,
and it must keep the same start and end time: a piece of track 3, interval
x..y, must land on track 4 in x..y." Read against origin/main (the local `main`
checkout is behind: ADR-0363's code, #1305, is only on origin/main).
New ADR: proposed 0368 (the coordinator reserves; 0367 is the last on
origin/main). Amends ADR-0363 (range edits) by reference, not by rewrite.

## 0. What exists on origin/main, and why the owner cannot do it

Exists:
- Range selection by dragging across a lane (`Drag::Kind::Range`,
  `edit_gestures.cpp`). Dragging vertically while selecting EXTENDS the range to
  more tracks (`drag_.track_end`); it cannot move anything.
- Cut / Copy / Paste of a range (`edit_clipboard_ops.cpp`): `copy_lanes`,
  `clear_range`, `paste_clip` (overwrite, splits at the edges, fades and
  crossfades handled), `channel_problem` (mono vs stereo refusal, held reason),
  paste to the selected track, multi-lane layout, Shuffle handling. One
  Compound, one undo step.
- ADR-0363 (#1305): nudge and body drag of a range on every picked track,
  `plan_range_shift` (`common/model/.../range_shift.h`), `shift_range`,
  `press_range_move` (`edit_range_edits.cpp`). Horizontal only; refused in
  Shuffle/Spot; MIDI tracks left alone with a notice; automation follows
  (`follow_move_ops`) or is reported (`note_left_behind`).
- ADR-0116: arrangement sections move/copy (whole timeline sections, not a
  track range). Comping (`edit_comping.cpp`): a dragged range on a take lane
  copies into the active playlist of the SAME track.

Missing or broken (the cause):
1. No gesture changes a range's TRACK. `MoveRegion` is per playlist
   (operations.h); `Drag::Kind::Move` and `shift_range` take only a time delta;
   `press_range_move` also needs >= 2 target tracks. A whole-region vertical drag
   does not exist either.
2. The Cut + Paste route loses the time. `select_track()` (and so click on a
   track, `track.select_next/previous`) clears the range
   (`sel_.start = sel_.end = sel_.insertion`) when the track changes, and
   `paste()` lands at `sel_.has_range() ? sel_.start : sel_.insertion`. After
   Cut, selecting track 4 leaves only a cursor where the click or the old
   insertion was, so the piece lands at the wrong time unless the user redraws
   x..y by hand on track 4 exactly (snap off: impossible to the sample).
3. No key and no command moves "the selection to the neighbour track".

## 1. Goal and user experience  (architect)

With a range x..y selected on track 3 the user can:
1. Drag: press inside the selected range (on a clip body, Smart or Grabber
   tool), drag down one row: a ghost of x..y shows on track 4 (and a "Copy"
   badge while Alt is held); release: the inside part of the clips is on track 4
   at x..y, track 3 is empty in x..y, material on track 4 in x..y is replaced,
   the selection is now x..y on track 4. ONE undo step.
2. Key: `edit.move_range_down` / `edit.move_range_up` (plus `edit.copy_range_down`
   / `_up`, catalog and menu only): same result without the mouse.
3. Cut / Paste: Cut the range, `track.select_next` (arrow down): the range x..y
   now sits on track 4 (time kept), Paste pastes at x. Pro Tools's route.
Rules:
- Regions straddling x or y are split there; the inside part moves, the rest
  stays (same split planning as Cut). Fades the cut removed are cleared, as Cut.
- Overwrite on the target by default; Alt = copy (source untouched); the
  destination is overwritten in both cases.
- Time is held at x..y: the drag's time delta is quantised by the grid and is 0
  inside a dead zone of 6 px; holding Shift locks the gesture to vertical (time
  delta forced to 0, exact x..y). A drag that also moves horizontally (no Shift,
  past the dead zone) moves in time too, by the snapped delta (the ADR-0363
  drag, now with a track offset).
- Several tracks (3 and 5, range picked): they move by the same row offset
  (3->4, 5->6). Refused whole if any destination is past the first or last track.
- Escape during the drag cancels it; a refused drop leaves everything as it was
  and holds the reason on the status line (`follow_notice_` / `why`).
Out of scope: whole-region vertical drag without a range (BACKLOG follow-up),
MIDI regions (left alone with the ADR-0363 notice), crossing playlists of take
lanes, moving automation to the target track (stays, see 4).
Acceptance: section 7.

## 2. Design  (visual-designer)
N/A - no new screen. The drag ghost reuses the range rectangle already drawn in
`timeline_scene.cpp` (`drag.kind == Range`): the same fill, on the destination
rows at the dropped x..y, dashed outline; a small "Copy" text while Alt is held.
Source rows keep the range, dimmed, while dragging. No faceplate.

## 3. Contracts and integrations  (architect + owner engineer)
- No model operation, no session format, no engine, no wire change: the
  Compound is made of existing members (`SplitRegion`, `TrimRegion`,
  `RemoveRegion`, `PlaceRegion`, `AddSource` when needed) exactly as Cut + Paste
  makes them, over two playlists. `kMaxCompoundMembers` (256) applies: a larger
  edit is refused whole with a reason, never cut short.
- Additive command ids in `contracts/api/include/sonora/command.h`:
  `edit.move_range_up`, `edit.move_range_down`, `edit.copy_range_up`,
  `edit.copy_range_down`; their `docs/protocol/ssp/v1/*.schema.json` files,
  `coverage.json`, `contracts/CONTRACTS.lock`, as ADR-0363's PR did for its
  headers. Protocol version: NO bump proposed (new catalog ids are additive,
  like earlier command additions); coordinator confirms against how
  `command.h` additions were versioned before; if it wants a bump, it reserves it.
- ADR-0368 (proposed number): "Move or copy a time range to another track":
  the decisions of section 4, the alternative rejected (a model planner), the
  Unverified list. Travels with the code; amends ADR-0363 section 4 in a line
  (a one-track range now also moves by body drag).
- Contract PR separate? No: owner asked one PR; the catalog change is additive
  and small, so it is the first commit of the same branch (slice A), as in #1305.
Reserved numbers: ADR 0368 (proposed), protocol none, session format none.
Acceptance: `tools/pre-pr.sh` clean (ADR number, lock); the coverage and keymap
tests (`ui/keymap/tests/test_keymap_coverage.cpp`, `contracts/api/tests`) pass
with the new ids.

## 4. DAW core  (rt-engineer)
N/A for the engine: nothing on the audio thread changes, the plan swap on
submit is the existing one. The edit logic is UI-side controller code on the
control thread, in a NEW file `ui/qt/src/edit_range_transfer.cpp` (the
existing `edit_range_edits.cpp` is 172 lines and `edit_clipboard_ops.cpp` is
414: neither grows). Decisions:
- `bool EditController::transfer_range(int row_offset, Frames time_delta, bool copy,
  std::string& why)`: the one path for drag, keys and the commands.
  1. Refuse when: no range; mode Shuffle or Spot (as `shift_range`, same
     wording); `row_offset == 0 && time_delta == 0`; the picked tracks
     (`range_targets`) plus `row_offset` leave [0, n); a destination is a MIDI
     track (source MIDI tracks: left alone with the notice, as ADR-0363);
     a destination whose active playlist is a Track Freeze playlist
     (`Playlist::freeze` set) or a hidden/inactive one: "<track> is frozen";
     channel mismatch through the existing `channel_problem`, so a stereo piece
     onto a mono track (and the reverse) is refused whole, naming both, with
     nothing changed (default; no down-mix, no splitting).
     No per-track lock exists on main (`record_safe` only blocks recording); if
     an edit lock lands later it joins this list.
  2. Per source track: `copy_range` of x..y into a `Clip` (existing function).
  3. Members, in this order, all from the one starting snapshot: for each
     playlist touched, ONE `clear_range` over its own span (source span x..y,
     destination span x+delta..y+delta; a track that is both a source and a
     destination, as 3,4 -> 4,5, is cleared once over the union of the two
     spans); then `paste_clip` of each clip onto its destination at
     x+delta, overwrite on (`clear=false` after the single clear, to avoid a
     second clear on a stale playlist). On a copy, source spans are not cleared;
     only destination spans are. Ids from `doc_.reserve_id()` as Cut and Paste do.
  4. Automation: stays on the source track (its parameters are another
     track's); `note_left_behind` reports the lanes that had points in x..y.
     Follow-edit (`automation_follows_edit_`) applies only to a same-track time
     move, as today.
  5. `submit_compound(members, "Move Range" / "Copy Range", "moved"/"copied", why)`:
     one undo step; undo restores both tracks. On success: selection = x'..y' on
     the destination tracks (`select_span`, or picked indices when not a run),
     `sel_.insertion = x'`.
- Multi-track keeps the offset: destinations = source rows + `row_offset`, in
  order; sources and destinations may interleave.
- Keyboard route: `track.select_next` / `track.select_previous` keep the time
  range when one is selected (moves the selection to the neighbour track, same
  x..y), instead of collapsing it. Implemented in `select_next_track` (not in
  `select_track`, which a click also uses: a click in a lane stays a new selection).
Deliverables / paths: `ui/qt/src/edit_range_transfer.cpp`, declaration in
`edit_controller.h` (one block, no other growth), `ui/qt/CMakeLists.txt`.
Acceptance: section 7 tests pass; the new file stays under ~300 lines.

## 5. Plugins, DSP, host
N/A - no processor or host change.

## 6. UI  (ui-engineer)
- `edit_gestures.cpp` / `press_range_move`: a body press inside the selected
  range starts the range drag with 1 or more target tracks (drop the
  `targets.size() < 2` test). `Drag` gains `row_to` and `copy` (interface
  state). `move()`: `row_to = clamp(track_at(y))`; time delta as today
  (`snapped(...)`), forced to 0 inside the 6 px dead zone and while Shift is
  held (Shift read from the mouse event's modifiers, passed in by the widget as
  Alt already is for other drags: follow `timeline_widget` event code).
  `release()`: `transfer_range(row_to - track, time_delta, copy, why)`; same-row
  releases keep calling `shift_range` (ADR-0363 behaviour unchanged).
- `timeline_scene.cpp`: ghost on the destination rows (section 2). Keep the
  file's growth in a helper in its own small file if it passes ~500 lines (it
  is 885 today: add the ghost in a new `timeline_scene_range_ghost.cpp`, not here).
- Commands: `session_model_commands_edit.cpp` (or the neighbouring commands
  file) maps the four ids to `transfer_range(+-1, 0, copy)` for the picked
  tracks; menu entries Edit > Move Range to Track Below/Above, Copy Range to ...
- Keymaps: `keymaps/protools.json` and `keymaps/logic.json`:
  `alt+shift+down` / `alt+shift+up` -> `edit.move_range_down/up`, "origin":
  "sonora", "verified": false, comment "Ours: Pro Tools and Logic have no
  default key that moves a range to the next track". Copy variants unbound (a
  drag with Alt, or the menu). The existing `track.select_next/previous` keys
  keep their chords and now carry the range (Cut, arrow, Paste). In Pro Tools
  the route is Ctrl+X, Down, Ctrl+V (Smart/Grabber drag is ours; Pro Tools drags a
  clip, not a selection: unverified, so the plan does not claim Avid parity).
  In Logic: Cmd+X, Down, Cmd+V; drag with the Marquee region selected. The
  implementer greps both files for `alt+shift+up/down` first; a conflict is
  resolved in favour of the existing binding and the chord changed here.
Deliverables / paths: `ui/qt/src/edit_gestures.cpp`, `edit_range_edits.cpp`
(`press_range_move`), `timeline_widget*.cpp` (modifiers), `timeline_scene*.cpp`,
`session_model_commands_edit.cpp`, `keymaps/*.json`, `docs/user/automation-and-range-edits.md`
(a "Move a range to another track" section; no screenshots committed).
Acceptance: section 7 `test_range_transfer` and the keymap tests pass.

## 7. Tests  (tester)
New `ui/qt/tests/test_range_transfer.cpp` (label `ui`, wired like
`test_range_edits.cpp`; no wall clock), through `EditController` with the
`range_rig`-style fixtures of `test_range_edits.cpp`:
1. Move 3 -> 4 at the same x..y: a region straddling x and y is split, inside
   part on track 4 with `position == x`, `source_offset` advanced by the split,
   track 3 keeps the outer parts, track 4's old material in x..y is gone and its
   outside parts are trimmed correctly; one `History` step (`undo` restores both
   playlists to byte-equal snapshots; `redo` repeats).
2. Copy (Alt): source unchanged, destination as 1.
3. `time_delta != 0` and Shift lock (delta 0): destination at x+delta / x exactly.
4. Multi-track picked {3,5}, offset +1: lands on {4,6}; interleaved {3,4} -> {4,5}:
   4 is cleared once, ends with 3's material in x..y, 5 has 4's old material;
   offset past the last track: refused, nothing changed.
5. Refusals, each with `why` naming the track and the history unchanged:
   stereo piece onto mono (and mono onto stereo), MIDI destination, frozen
   destination, Shuffle and Spot modes, empty range, more than 256 members.
6. Automation stays on the source track and the held note names its lanes.
7. Cut, `select_next_track(+1)`, Paste: lands on track 4 at x (the regression for
   section 0 item 2); `select_track` by a click still collapses the range.
8. Gesture: press inside the range, `move()` to the next row, `release()`: as
   test 1; Escape (`cancel`) leaves nothing; a same-row drag still goes to
   `shift_range` (existing `test_range_edits` unchanged and green).
Existing tests to adjust if they assert that `select_next_track` collapses a
range (grep `select_next_track` in `ui/qt/tests`).
Keymaps/catalog: `ui/keymap/tests/test_keymap_coverage.cpp`, `ui/qt/tests/test_keymaps.cpp`,
`contracts/api/tests` for the four ids and their schemas.
Commands (the PR gate is the micro build): `tools/micro-build.sh` reaches
`sonora_ui_qt` tests; local: `tools/build-slot.sh ctest -L ui -R 'range|keymap'`
on the narrowest build. `tools/local-ci.sh --dry-run` is run by the lead.

## 8. QA  (tester)
By hand or the UI test harness: (a) tracks 3/4 with clips straddling x..y, drag
down, check ruler positions of the dropped part to the frame with grid Off;
(b) the same with Shift and a sloppy horizontal wobble; (c) Alt copy; (d) Cut,
Down, Paste; (e) undo/redo once each; (f) stereo to a mono track refused with a
readable status line; (g) picked tracks 3 and 5; (h) Shuffle mode refuses; (i)
record-armed target during a take: not applicable while rolling (edits already
refused by the existing take rules), check the message. Screenshots are not committed.

## 9. Quality checks
- Sanitizers: none beyond the micro build's; no RT code. `rt-safety-auditor`: N/A
  (confirm no file under `engine/` or the plan path is in the diff).
- Modularity: new file `edit_range_transfer.cpp`, no growth of
  `edit_clipboard_ops.cpp` (414) or `timeline_scene.cpp` (885, ghost in a new
  file); `edit_controller.h` gets one declaration block only.
- Code review focus: the single-clear rule for tracks that are both source and
  destination; ids reserved exactly as many as used; no `Compound` over 256;
  the refusal leaves the clipboard and the selection untouched.
- Docs: `docs/user/automation-and-range-edits.md`, ADR-0368, `brain/INDEX.md` line
  (the implementer, with the ADR; the architect does not edit INDEX in this plan).

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`;
comments say why; C++17, 4-space indent.

## 11. Dependencies and order
Delivery: ONE PR, one feature, grouped in the UI/edit context. The three slices
share a branch and are ordered A, B, C (A is a small first commit; B and C
can be one agent's work if the lead prefers a single implementer: the
senior takes A+B).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A command ids, schemas, lock, ADR-0368 | contract-engineer (or ui-engineer) | S | high (contracts/) | opus | sub/move-range/contract | origin/main | `contracts/api/include/sonora/command.h`, `docs/protocol/ssp/v1/*`, `contracts/CONTRACTS.lock`, `brain/decisions/ADR-0368-*.md`, `brain/INDEX.md` |
| B transfer_range, gesture, ghost, commands, tests | ui-engineer | L | med (one feature; Undo covers a mistake) | sonnet | sub/move-range/edit | A | `ui/qt/src/edit_range_transfer.cpp`, `edit_gestures.cpp`, `edit_range_edits.cpp`, `edit_controller.{h,cpp}`, `timeline_scene_range_ghost.cpp`, `timeline_widget*.cpp`, `session_model_commands_edit.cpp`, `ui/qt/tests/test_range_transfer.cpp`, CMake |
| C keymaps and user doc | ui-engineer | S | low | haiku | sub/move-range/keys | A | `keymaps/protools.json`, `keymaps/logic.json`, `docs/user/automation-and-range-edits.md` |
Integrator: lead names one (merges sub-branches into `feat/move-range-to-track`).
Single PR title: "Move or copy a time range to another track at the same time, one undo step (ADR-0368)".
Not a partial PR: nothing here needs hardware or an owner decision.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Overwrite or insert on the target | Overwrite (Pro Tools paste-to-selection); Shuffle mode refused |
| Stereo piece onto a mono track (and back) | Refuse whole with a held reason naming both tracks; no down-mix |
| Frozen target | Refuse ("<track> is frozen") |
| Locked track | N/A: no edit lock on main; joins the refusal list when one lands |
| Automation on the range | Stays on the source track; reported by `note_left_behind` |
| Take lanes / comping | Untouched; the destination is the active playlist; a take-lane drag stays comping |
| Time held at x..y | Snapped delta, 6 px dead zone, Shift = hard vertical lock |
| Copy modifier | Alt on the drag; copy commands in menu, unbound keys |
| Single-track range body drag now moves only the inside part (was: whole region) | Yes, consistent with ADR-0363; noted in ADR-0368 |
| Whole-region (no range) vertical drag | Separate BACKLOG follow-up: `ui.editing.region_drag_to_track` |
| Moving a MIDI range to another MIDI track | Out of scope, left alone with the notice |
| Protocol bump for four new command ids | None proposed; coordinator confirms |
| Where the planner lives | In the UI controller over the existing helpers; a model planner (as `range_shift.h`) is a later refactor-only PR if the agent/MCP needs it |
| Does Pro Tools Up/Down keep the timeline selection, and does Shift constrain a drag to one axis | UNVERIFIED (assumption); researcher: read Avid's Shortcuts Guide (Edit Selection and Grabber chapters); until read, bindings are marked `origin: sonora`, `verified: false` |
| Logic: Marquee drag of the selection across tracks | UNVERIFIED; same research item; Logic bindings are ours |

## 13. Done =
- [ ] slice A (ids, schemas, lock, ADR-0368) committed first on the branch
- [ ] slices B and C merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
