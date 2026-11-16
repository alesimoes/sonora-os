# Plan: session.empty_default - a new session starts with no tracks

Status: approved (owner decision, 2026-11-15: "A new session must not come
with all tracks already created; I create a project and I select what I
need."). Grade: L / high (engine session creation) -> senior.

## 1. Goal and user experience  (architect)

A new session (engine started without `--tracks`, File > New Session) opens
Master only. The Edit window says "No tracks — Track > New… (Ctrl+Shift+N)".
An existing session opens with its own tracks; templates keep theirs.

## 2. Design  (visual-designer)

One caption-sized tertiary line centred in the empty track area. No new scene.

## 3. Contracts and integrations  (architect + owner engineer)

No wire or contract change. `engine_document(session, tracks)` overload in
`engine/control/closed_take.h` (engine-owned). No ADR: ADR-0018 governs the
sessions folder, not the starting track count.

## 4. DAW core  (rt-engineer)

The engine's tracks are record slots sized at construction for the audio
thread; they stay one per capture channel (the old `auto`). Only the
starting *document* is empty. A model track made later records into the
slot at its position, so nothing is allocated on the audio thread.
`--tracks N|auto` keep their meaning and also give one model track per slot
(acceptance scripts); `--record`, `--arm*` and `--place` keep the full
document. `tools/run-sonora.sh` no longer passes `--tracks auto`.

## 5. Plugins, DSP, host

N/A: no plugin change.

## 6. UI  (ui-engineer)

`SessionModel::makeNewSession` makes a 0-track session. EditWindow.qml empty
state. The New Tracks dialog and toolbar are other agents' work; untouched.

## 7. Tests  (tester)

`engine/control/tests/test_empty_session.cpp`: empty document, process()
runs, AddTrack, arm, record, the take lands on the new track.
`ui/qt/tests/test_io_setup.cpp`: File > New Session has no tracks.

## 8. QA  (tester)

Start `tools/run-sonora.sh`: Edit window empty state; Track > New; record.

## 9. Quality checks

RT path untouched (no change reachable from `Session::process()`).

## 10. Code standards

Per CLAUDE.md.

## 11. Dependencies and order

None.

## 12. Risks and open questions

- The driver's "N capture channels but only M tracks" line (drivers/, the
  driver squad's) now only fires when the slots really are fewer than the
  channels (no device at start, 8 default slots, a larger interface later),
  which is true, so it is left; rewording goes to driver-engineer if wanted.

## 13. Done =

Tests above pass; new session shows the empty state.
