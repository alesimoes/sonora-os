# ADR-0372: Clear a whole automation lane

Status: Accepted (ui-engineer, 2026-12-12; plan `planning/plans/automation-clear-button.md`).

## Summary

Each automation lane header (Volume, Pan) gets a Clear button
that removes every breakpoint of that lane as one undoable edit, and the Edit
menu gets Clear All Automation on Track (one Compound over the track's
non-empty lanes). A whole-lane clear is a `model::EditAutomation` over the
full frame range with an empty point list; there is no new model operation,
no session format change and no protocol bump. The two commands are
Interface-domain catalog additions (precedent: `automation.dip`, ADR-0363;
`edit.move_range_*`, ADR-0368).

## Context

Automation was cleared only by selecting a breakpoint or a range and pressing
Delete or Ctrl+B (`EditController::automation_clear`). Nothing cleared a lane,
so an engineer who wanted the static fader back had to select the whole lane.

## Decision

1. `clear_lane_op` (`ui/qt/src/automation_edit.cpp`) builds the edit: `from`
   0, `to` `kMaxInteger`, no points; false for a lane with none (no edit, no
   undo step). The model's applier already removes a lane left empty
   (`apply_mix.cpp`), so Undo restores the points exactly.
2. The button clears the whole lane and ignores any selection. Edit > Clear
   (Delete, Ctrl+B) is unchanged and still clears the selected point or range.
3. After the clear the parameter has no lane, so by ADR-0027 section 1 it plays
   its static value in every mode, Read included: the pan, and for Volume the
   track at its fader (a Volume lane is an offset on the fader since
   ADR-0373, so no lane is 0 dB of offset). The fader shows the document's
   static value, not the last value the lane held.
4. No dialog: Undo is the safety net, and the status line says what went.
5. Refused, with a held notice "stop the transport before clearing a lane that
   is being written": the track's mode is Touch, Latch, Write, Trim or
   Write/Trim and the transport is rolling, since the engine's writer is
   feeding the lane. Stopped, any mode clears; Read and Off clear while
   rolling like any lane edit. The transport is read as the command runs.
6. `automation.clear_lane` (target: the track row; argument: the lane's index
   in `autolaneNames`) and `automation.clear_track` (target: the track row)
   have no default key. Both are `view_only` in the SSP coverage: a
   selection-driven UI gesture whose agent equivalent is `automation.edit`
   with an explicit lane and range. `automation.edit` accepts an empty point
   list (`tools/agent/ssp/write_auto.cpp` only checks the points it is given),
   so the agent can clear a lane; no contract change is needed for that.
7. The button is dimmed on a lane with no points (`autolaneHasPoints`) but
   stays clickable so the click can say why nothing went.

## Consequences

- `contracts/api/include/sonora/command.h` gains two catalog ids and
  `CONTRACTS.lock` is regenerated; the wire format is untouched.
- Plugin, send and mute lanes are not disclosed in the header yet; the builder
  takes the lane, so they inherit it when they are.
- Amended by ADR-0373: Volume lanes are offsets on the fader and the Volume
  Trim lane is folded into Volume, so a track discloses two lanes (index 0
  Volume, 1 Pan) and Clear on the Volume lane means "the track at its
  fader".
