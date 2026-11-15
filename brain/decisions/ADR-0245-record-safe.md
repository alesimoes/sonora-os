# ADR-0245: Record Safe per track (protocol 75, session format 28, window format 23)

Status: Accepted (2026-11-15; architect decisions delegated by the owner 2026-11-14)

## Summary
A track can be made record-safe, as in Pro Tools: the engine then refuses to
record-arm it, so Arm All, a group press or a stray arm key never records over
a finished take. The flag is `TrackMix::record_safe`, carried in `SetMix` like
TrackPunch (ADR-0043), saved with the session and never an undo step. It is
toggled by the interface command `track.toggle_record_safe` and by Ctrl-click
on a track's R button; the R button shows it as solo safe shows on S, recessed
with a padlock.

## Context
`ui.record.punch_loop` left per-track record safe open. TrackPunch (ADR-0043,
protocol 48) set the shape: a per-track record setting in the mix, edited by
the interface as a document change, read by the engine on the control thread.
The arm commands already ask `may_arm_track` whether a track may be armed
(ADR-0014 M-1: MIDI and instrument tracks may not).

## Decision
1. **Model.** `TrackMix::record_safe`, default false, audio tracks only:
   `mix_problem` refuses it on a MIDI or instrument track. It is part of
   `TrackMix::operator==`.
2. **Arming rule in the model.** `model::may_record_arm(document, track, why)`
   (`sonora/model/record_arm.h`) is the one rule: not a MIDI or instrument
   track, not a record-safe one; a track past the document's end may.
   `engine/control`'s `may_arm_track` delegates to it, and so does the fake
   engine (`contracts/api/testing`), so interface tests meet the engine's own
   refusal text.
3. **Engine.** Control thread only; nothing reaches `Session::process()`.
   `track.toggle_arm` refuses a safe track by name ("\"Vox\" is record-safe;
   take Record Safe off to arm it"); `track.arm_all` passes it by and fails
   only when no track is left to arm; a group press leaves a safe peer alone
   (both through the existing `may_arm` hook). A track made safe while armed
   loses the arm in `PlaybackController::apply_monitoring`, as a MIDI track
   does, but not while a take records: arming is fixed for a take. When the
   transport leaves Recording, `PlaybackController::follow_take_end` (called
   from the server's `follow_transport`) runs `apply_monitoring` again, so a
   track made safe during a take is not armed for the next one; the fake
   engine does the same.
4. **Wire, protocol 75** (reserved by the coordinator; 72 to 74 are other
   work's). `record_safe` is a required key of a track mix in the operation
   codec (`SetMix`, `AddTrack`, `Compound`) and in the undo window. A peer of
   74 or lower is refused at Hello.
5. **Undo window format 23** (22 is ADR-0244's): each track mix carries
   `record_safe`. `fixtures/operations.bytes` gains the key in its three mixes.
6. **Session format 28** (27 is ADR-0244's; its step is `carried` here until
   that work lands its own). An audio track carries `"record_safe": true`
   only when safe, after `track_punch`; `false` is refused so a file says it
   one way. The v27->v28 step (`session_file_record_safe.cpp`) fills nothing
   in: an older file opens with no track safe, and one at 27 or lower that
   holds the key is refused, as a reader of that version would.
7. **Command.** `track.toggle_record_safe` (target Track, domain Interface)
   flips the flag through `EditController::toggle_record_safe`; a MIDI or
   instrument track is refused by name. No default key: neither vendor's
   documented shortcut list has one.
8. **Interface.** `RecordArmButton.qml` (modelled on `SoloButton.qml`)
   replaces the plain R in the Edit window's track header and on the Mix
   strip; it lights from the engine's arm and recesses with a padlock from
   `SessionModel.recordSafes` (the replica). `ShellModel::armClick` sends
   `track.toggle_record_safe` on Ctrl-click (Pro Tools' Command-click).
   A refused arm is held with the record refusals (`ShellModel::recordRefusal`,
   the Transport bar's notice) until the operator arms, plays or stops, not
   left on the 2.5 s status line.

## Consequences
- A session saved by this build with a safe track does not open in a build
  that reads only up to 27; one without a safe track differs only in its
  version number.
- The integrator merging ADR-0244 replaces the `carried` 26->27 step with
  its own and keeps 28 as this one.
- Turning safe on disarms a track silently (the padlock is the feedback); the
  operator sees the R go dark with the padlock on it.

## Alternatives
- **A separate padlock button in the header.** The header row is full (R, I,
  S, M, automation, gain); Pro Tools puts record safe on the R itself.
- **Refusing safe on an armed track in the interface.** The interface does not
  own the arm state; the engine disarming once no take runs keeps one rule.
- **Writing `record_safe` on every audio track.** Would have changed every
  saved file and every test that downgrades a current file; written only when
  true, as `hardware` and `key_bus` are.
