# Plan: ui.new_tracks_dialog - Pro Tools New Tracks dialog, confirmed multi-delete

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15
Every section is filled or says `N/A - <reason>`.

Checked 2026-11-15: not on origin/main (`git log origin/main -S NewTracksDialog` empty;
`newTracksPanel` still asks a count only, `EditController::new_tracks(int, why)` makes mono audio).

## 1. Goal and user experience  (architect)
Owner: drums on a UMC1820, "5 mono and 2 stereo" in one go.
1. Track > New... (Ctrl+Shift+N) opens one compact dialog (replaces `newTracksPanel`).
2. Rows, one per line: [count] [Mono|Stereo] [Audio Track|Aux Input|Master Fader] [- / +].
   Default: one row, 1 Mono Audio Track. `+` appends a row copying the last one; `-` removes
   (disabled at one row). Tab moves between fields; Return = Create, Esc = Cancel.
3. Optional Name prefix field (empty = today's "Audio N" / "Aux N" numbering; "Kick" ->
   "Kick 1", "Kick 2"; a prefix with a count of 1 gives just the prefix, de-duplicated).
4. Option "Assign inputs" (default on): audio tracks take consecutive free capture channels in
   row order; a stereo track takes the next two free channels (1-2, 3-4...), mono one. Free =
   not used by an existing audio track (today's rule, extended to pairs). Past the device's
   channel count the track is made with no input... see 12.
5. Tracks are inserted below the selection (end if none), rows in row order, one undo step
   ("New Tracks"), the first new track selected. Aux Inputs are buses: AddBus appends them to
   the aux display order (they cannot sit between tracks); the dialog says so in a one-line hint.
6. Master Fader: the Master already exists and one per session is the model (`kMasterOutput`,
   `SetMonitorBus`); the type is shown disabled with the hint "The session has one Master".
   MIDI / Instrument Track: not offered (out of scope; model has `TrackKind::Midi/Instrument`
   but the owner scoped MIDI out).
7. Track > Delete: a track with clips (any playlist with a region) asks "Delete N tracks and
   their M clips? Undo restores them." with Delete / Cancel (Return = Delete). An empty
   track deletes at once. A multi-selection (`sel_.tracks > 1`, contiguous) deletes all
   selected tracks, one compound, one undo step, one confirm.
8. "One mono track per input" (coordinator input, research PR #866: the UMC1820 shows 10 capture
   channels here, 18 only with an ADAT unit present at power-up; picking a USB device in
   Preferences does not resize the session, so a session made on onboard audio stays at 2 tracks).
   One action, offered in the New Tracks dialog (button "One mono track per input", it replaces the
   rows with a single row of N mono audio tracks, N = the device's capture channels minus the
   inputs existing tracks already use, so Create makes them) and in the notice shown after a
   device is picked in Preferences ("10 inputs, 2 tracks: make 8 more?"). Default: offered, never
   automatic, since a pick must not add tracks silently. Uses the same spec/controller as above.
Out of scope: MIDI/Instrument, non-contiguous selection, timebase/"Samples|Ticks" row field,
playlist-per-row options, templates.
Acceptance: `track.new` with `"5x1,2x2"`-style rows makes 5 mono + 2 stereo tracks in one undo step;
delete of 3 selected tracks with clips asks once and removes 3.

## 2. Design  (visual-designer)
Compact Pro Tools/Logic look: a 460 px wide panel, 24 px rows, Theme tokens, own names, no
brands (`.claude/rules/design-faceplates.md`). Row: 52 px count field, two segmented/combo
fields, round -/+ buttons at row end. Footer: Name prefix, Assign inputs checkbox, Cancel / Create.
Delete confirm reuses the in-panel confirm pattern (like `templatePanel.confirming`), not a modal OS dialog.
Deliverables: spec in the PR body; scenes `new_tracks_dialog` (3 rows) and `delete_tracks_confirm` in
`ui/qt/src/scenes/edit_tracks.cpp`, images under `docs/images`.
Acceptance: screenshots opened by the author and listed in the PR.

## 3. Contracts and integrations  (architect + owner engineer)
Finding: NO contract change. `model::AddTrack` already has `channels` (1 or 2) and `mix.input`
(one capture channel per track channel); `AddBus` makes aux inputs; `RemoveTrack` and `Compound`
(`kMaxCompoundMembers` 256) cover multi-delete; the Master exists. The UI submits these through
`EditController::submit`. The command argument is a string (`CommandContext::argument`), so the
rows go as a compact text spec parsed in the UI: `rows;prefix;assign` e.g.
`5:mono:audio,2:stereo:audio;Drums;1`. A bare "3" stays valid (3 mono audio) so the existing
scene, tests and keymaps keep working.
Reserved numbers: ADR-0272 (UI behaviour: row spec, input assignment rule, aux placement, confirm
rule). Protocol 89: reserved but NOT used; the coordinator releases it (no wire change, so
`kProtocolVersion` stays 78 on main).
Acceptance: `git diff --stat` shows nothing under `contracts/` or `common/model`.

## 4. DAW core  (rt-engineer)
N/A - no engine, model or RT change; everything is an existing operation. Nothing runs on the
audio thread.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - none.

## 6. UI  (ui-engineer)
Three slices, one domain each, in `ui/qt/` (files under ~500 lines; `edit_tracks.cpp` is split
first if it would grow past that, in its own commit only if refactor-only rules allow: put new
code in new files `new_tracks_spec.{h,cpp}` and `edit_tracks_new.cpp`):
- U1 spec + controller: `NewTracksSpec` parser/validator (rows, prefix, assign; total <= 255;
  count per row 1..255), `EditController::new_tracks(const NewTracksSpec&, why)` building
  AddTrack(channels 1|2, kind Audio, inputs by the assignment rule) and AddBus for aux, plus the
  reorder; `new_tracks(int)` becomes a wrapper. `track.new` command accepts the spec.
- U2 QML: the dialog in a new `ui/qt/qml/NewTracksDialog.qml` (Main.qml only instantiates it;
  Main.qml is already large), `newTracksRequested` shows it, Create calls `invokeWith("track.new", -1, spec)`.
- U3 delete: `EditController::delete_tracks(first, count, why)` as one Compound of RemoveTrack;
  a `track.delete` query `deleteNeedsConfirm()` (clip count over the selected range) and the
  confirm bar in QML; selection after delete as today (row that took its place).
- U2 also adds the per-input button and the post-device-pick offer (QML notice bound to the
  device-changed signal and the capture channel count from the audio device snapshot, ADR-0248).
Acceptance: section 1 flows work from keyboard only.

## 7. Tests  (tester)
- `ui/qt/tests/test_new_tracks_spec.cpp`: parser accepts/rejects, "3" legacy, limits.
- extend `test_tracks.cpp` (new `test_new_tracks_rows.cpp` if it passes 500 lines): 5 mono + 2
  stereo -> 7 tracks, channels, inputs 0..4 then pairs (5,6),(7,8); existing inputs skipped;
  inserted below selection in row order; one undo removes all; aux rows add buses; prefix names;
  delete of a range with clips; undo restores; per-input action with a fake 10-channel device and 2 existing tracks makes 8 mono tracks on inputs 2..9 (free ones), and none when all are used.
- QML/scene: `new_tracks_dialog`, `delete_tracks_confirm` scenes build headless.
Labels: ui module labels per ADR-0007 section 7. `tools/micro-build.sh` is the gate.
Acceptance: `tools/build-slot.sh ctest -L ui -R tracks` green (output pasted in the PR).

## 8. QA  (tester)
Drum session: 8 mono + 2 stereo with prefix "Drums", arm all, check inputs 1-8 and 9-10 pairs in the
routing matrix; undo; redo. Delete 3 selected tracks with clips: one prompt, Esc cancels, Return
deletes, undo restores clips. Empty track deletes without a prompt. Return/Esc/Tab keys.

## 9. Quality checks
No RT path touched, so no RTSan/TSan beyond the micro build. File size under ~500 lines. Reviewer
focus: assignment rule edge cases, undo as one step, `kMaxCompoundMembers` (rows total + reorder <= 256).
Docs: ADR-0272, `brain/INDEX.md` line, keymap/help text for Track > New.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
No contract PR. One feature branch, one PR, grouped by context (UI/track menu). Order: U1 -> U2 and U3
in parallel (both need U1's controller file layout; U3 is independent of the spec) -> integrator.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| U1 spec + controller + command | ui-engineer | M | med | sonnet | feat/ntd-core | origin/main | ui/qt/src/new_tracks_spec.*, edit_tracks_new.cpp, session_model_commands_track.cpp |
| U2 dialog QML + scene + ADR-0272 | ui-engineer | M | low | sonnet | feat/ntd-qml | feat/ntd-core | ui/qt/qml/NewTracksDialog.qml, Main.qml, scenes/edit_tracks.cpp, brain/ |
| U3 multi-delete + confirm | ui-engineer | M | med | sonnet | feat/ntd-delete | origin/main | edit_tracks.cpp, session_model_commands_track.cpp, QML confirm |
| Tests | tester | M | low | sonnet | feat/ntd-tests | slices | ui/qt/tests/ |
Integrator: integrator (U1 and U3 both touch session_model_commands_track.cpp).
Single PR title: ui.new_tracks_dialog: New Tracks dialog with rows (mono/stereo, audio/aux), input assignment, confirmed multi-delete

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Inputs past the device's channel count | Make the track with no input and say so in the dialog result line; never refuse the whole create |
| Device channel count | Use the capture channel count the engine reports for the chosen device (ADR-0248); the "per input" action is hidden if it is unknown. Unverified: that 10 vs 18 is reported at pick time, not only at power-up; researcher/PR #866 measured 10 on this machine, hardware without ADAT only |
| Per-input offer after a device pick | A dismissible notice, never automatic |
| Master Fader row | Disabled with a hint (one Master exists); revisit with a multi-Master model |
| Instrument/MIDI | Not offered (owner scoped out); model supports them later via the same row |
| Aux placement | End of aux order (AddBus semantics); stated in a hint |
| Non-contiguous selection delete | Out of scope; selection is a contiguous range today |
| Stereo pair alignment | Next two free channels, odd-aligned preferred (1-2, 3-4), unaligned if the free run is not aligned |
| Dialog state memory | Last rows kept for the session, reset on restart |

## 13. Done =
- [ ] no contract PR needed (confirmed in section 3)
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
