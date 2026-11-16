# Plan: ui.track_input_selector - pick a track's input on the track and on the strip

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15

## 1. Goal and user experience  (architect)
The owner tried the Qt UI with an 18-input interface: the only place to choose
a track's input is Setup > I/O Setup... Pro Tools puts it on the track.
- The Edit window track header and the Mix window channel strip (top slot,
  where a console reads "input") show the input as a button: "In 3" (mono),
  "In 3-4" (stereo), or the user's name from I/O Setup. A click opens a list
  of the interface's inputs (names from I/O Setup). A mono track picks one
  input; a stereo track picks the first input of a pair and takes the next
  channel with it. Entries that would run past the last input are greyed
  (same rule as I/O Setup).
- Same refusals as I/O Setup, same words (track is recording a take; engine
  not answering). MIDI and instrument tracks and buses show no input button.
Out of scope: two-click stereo pair picking, input groups, a new contract,
renaming inputs here (stays in I/O Setup).
Acceptance: see 6 and 7.

## 2. Design  (visual-designer)
N/A - reuses the existing SButton and the popup list style of `ioInputPicker`
in ui/qt/qml/IoSetupWindow.qml; no new faceplate.

## 3. Contracts and integrations  (architect + owner engineer)
No contract change. Already on origin/main: `IoSetupModel::setTrackInput(row,
input)` (ui/qt/src/io_setup_model.cpp, `pickInput`) submits a model `SetMix`
with `TrackMix::input` through the document, with the engine's input count,
the recording guard and the refusal text. Checked: no input selector exists in
EditWindow.qml or ChannelStrip.qml. Protocol 80 is therefore NOT used; the
reservation is released.
Reserved numbers: ADR none, protocol none, formats none.
Acceptance: `git diff origin/main -- contracts` is empty.

## 4. DAW core
N/A - no engine work; the SetMix path is unchanged.

## 5. Plugins, DSP, host
N/A - none.

## 6. UI  (ui-engineer)
1. Extract the picker from IoSetupWindow.qml into `InputPicker.qml` (a popup
   bound to an IoSetupModel and a track row). I/O Setup uses it too, so there
   is one list, not two. Keep objectNames `ioInputPicker`, `ioTrackInput<row>`.
2. Make the model reachable outside the I/O Setup window: the shell already
   owns it; inject it into EditWindow and MixWindow through the existing
   shell/session properties (no new singleton).
3. EditWindow.qml header, next to `editInput<index>` (~line 616): button
   `editTrackInput<index>`, audio tracks only; elide long names, full text in
   a tooltip.
4. ChannelStrip.qml top slot: button `stripInput<track>`. Note `input<track>`
   is the input-monitor button; do not reuse that name.
5. The buttons refresh when the model changes, and show the refusal text when
   a take is recording on the armed track.
Files: ui/qt/qml/InputPicker.qml (new), IoSetupWindow.qml, EditWindow.qml,
ChannelStrip.qml, MixWindow.qml, ui/qt/CMakeLists.txt, screenshots of the
Edit and Mix scenes under docs/images (regenerate, open, list in the PR).
Acceptance: micro build of the ui targets through `tools/build-slot.sh`;
test_ui_io_setup and the new tests pass; screenshots regenerated.

## 7. Tests  (tester)
- Extend ui/qt/tests/test_io_setup.cpp (label ui): a stereo track at input 17
  of 18 is refused with the I/O Setup words; picking from the header path and
  from the strip path produce the same SetMix.
- A QML-load smoke test (follow the existing offscreen tests): the button is
  present for audio tracks, absent for bus, MIDI and instrument tracks.
- `tools/local-ci.sh --dry-run`: ui context only.
Acceptance: `ctest -L ui` for the touched targets is green.

## 8. QA  (tester)
Mono track picks input 5; stereo track picks 3 and shows "In 3-4"; a change on
the strip shows on the header and in I/O Setup; arm and record, then try to
change: refused with the reason; engine down: button disabled with the
reason; save and reopen keeps the input.

## 9. Quality checks
No RT code touched. File size: IoSetupWindow.qml and EditWindow.qml are large;
the extraction must shrink IoSetupWindow, and EditWindow adds under 30 lines
(own component if more). Review focus: one picker, no input rules duplicated
in QML (the rules stay in `pickInput`). Docs: none beyond screenshots.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
No contract PR. One feature, one PR, one slice (one context: ui/qt qml plus
IoSetupModel). Group order: this one lands first, then
ui.plugin_picker_filter_groups (they touch different QML; the integrator
rebases if they meet).
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A. picker extraction, header and strip buttons, tests | ui-engineer | M | med | sonnet (pleno) | feat/ui-track-input | origin/main | see 6 |

Integrator: none (single slice).
Single PR title: ui.track_input_selector: pick a track's input on the Edit header and the Mix strip

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does the existing command cover stereo? | Yes: `pickInput` writes `channels` consecutive inputs, so stereo takes first and first+1. |
| Odd starts for stereo (2-3)? | Allowed, as in I/O Setup; no pair-alignment rule. |
| Names or numbers? | The I/O Setup name if set, else "In N". |
| Is IoSetupModel safe to share across windows? | Assumption: it reads the document and the engine's input count. The tester confirms with both windows open; if it is not, the fix is in the model, not a second copy. |

## 13. Done =
- [ ] contract PR merged (N/A, none)
- [ ] slice merged
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
