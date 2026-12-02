# ADR-0355: The click strip: level, mute and output

- Status: Accepted (engine and model; the Mix window strip is the UI squad's slice)
- Date: 2026-12-01
- Amends: ADR-0020 §2 (where the click plays and how loud)
- Protocol: 119 (118 is ADR-0353's; 120 is reserved for ADR-0354): settings
  may carry "click", and the commands `click.set_level`, `click.toggle_mute`,
  `click.set_output`. Session format 33, window format 27. No message layout
  and no state layout change (layout 13 was offered and is not needed).

## Summary

The click gets a strip like a track's: a fader (-inf to +6 dB, 0 dB being the
level every session had), a mute, and an output chosen from the same entries
as a track's Out: the Master (the default and the behaviour before), or a
device output pair or a single device output. A click routed to device
outputs plays there only, never on the Master too. The click already follows
the marked tempo map, every entry with its bpm and meter (ADR-0020 §1,
`click_segments()` makes one segment per entry; engine/control's
`test_click_control` checks four tempo and meter changes against
`MusicalMap`), so nothing changes there.

## Decision

1. **Model.** `model::ClickBus` (`sonora/model/click_bus.h`, its own header)
   is a member of `SessionSettings`: `gain_db`, `mute`, `hardware`
   (`kClickOnMaster` = 0xFFFF, or the first device output) and
   `hardware_width` (1 or 2, as an output path's, ADR-0273). It is a setting,
   so `SetSettings` carries it and no Operation is added (the variant trap
   in code-structure.md); like a fader it is outside edit undo (ADR-0022 §3).
   `settings_problem()` checks it: gain in [-144, +6], width 1 or 2, a width
   of 1 only on a hardware route, the route inside `kMaxOutputChannels`.
2. **File and wire.** The key "click" is written only when the strip is not
   the default, each member only when it says something (`hardware_width`
   only when 1). Session format 33: a version 32 file opens with the default
   strip, and one that holds "click" is refused (`v32_to_v33`). The operation
   codec and the undo window carry it the same way (window format 27).
3. **Engine.** `Click::set_level(db, mute)` stores one linear gain in an
   atomic (the `pow` on the control thread); the audio thread ramps from the
   last block's gain to it linearly across the block, so a fader move never
   steps. The count-off follows the same fader. `PlaybackController::show()`
   hands it the document's values; the plan builder writes `click_out` from
   the route (both sides the same output for a mono route, which the click
   mixes once). A route past the device's outputs plays nowhere, as before.
   No allocation, lock or call other than a relaxed load is added to
   `process()`.
4. **Aux bus.** Routing the click into an aux bus is not in this decision:
   the click is mixed after the graph, and feeding a bus needs a graph node.
   No feedback is possible with the routes offered, the click having no input.
5. **Commands.** `click.set_level "<dB>"|"-inf"`, `click.toggle_mute`,
   `click.set_output "master"|"<n>"|"<n> mono"` (n from 0, as the model),
   parsed once in `sonora/model/click_strip_edit.h` for the engine and the
   fake engine; each applies a `SetSettings`, allowed during a take.

## Consequences

- The state block does not mirror the strip: the interface reads it from its
  replica's settings, as it reads the session key.
- UI (ui-engineer, request): a Click strip in the Mix window, shown while the
  click is on, with the fader and dB scale, mute and the Out chooser button
  issuing the three commands; Preferences > Session unchanged.
