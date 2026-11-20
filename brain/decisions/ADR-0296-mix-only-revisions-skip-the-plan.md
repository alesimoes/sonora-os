# ADR-0296: Mix-only revisions do not rebuild the playback plan

Status: Accepted (2026-11-19; plan planning/plans/ui.mix_move_latency.md,
slices B and D)

No protocol, session format, window format or state-block change.

## Summary
A model revision whose every operation is on an allow-list of mix-value
operations (`SetMix`, `SetSendMix`, `SetBusMix`, `SetVcaMix`) writes the
mix atomics through `PlaybackController::apply_mix()` and does not call
`show()`: no `build_plan()`, no publish, no `serve()`. Anything not on the
list, or a compound with one such member, rebuilds as before. The
"playback: the session as edited cannot be played" notice is posted once
per distinct fault, not once per failing edit. A client that leaves
mid-ride gets gain, pan and trim put back. The client half (no model
operation while a control is held, one `SetMix` at release) is slice A of
the same plan, in the UI.

## Context
`brain/research/2026-11-19-mix-move-latency.md`: every `SetMix` rebuilt and
republished the whole plan. `build_plan()` is superlinear in segments
(6 ms at 1 600, 71 ms at 6 400, more than 1.1 s at 20 000), so 250 pan moves
on 32 tracks x 200 regions took 18.9 s to drain and at 100 x 200 did not
finish in 280 s, with every other request queued behind them. The pan was
already heard at once through `ParameterChange` and the atomics; the plan
work was waste. With the engine out of descriptors each rebuild failed and
posted the notice again: 250 notices for 250 moves.

## Decision
1. **Classifier** (`engine/control/include/sonora/revision_kind.h`,
   `src/revision_kind.cpp`): `mix_only(op)` is true for a leaf on the
   allow-list and for a non-empty compound all of whose members are; false
   for everything else, so an operation added to the model later rebuilds
   until it is proven and listed. `test_mix_only_revision` holds a table
   with one row per `Operation` leaf and fails when the count differs from
   `Operation::kinds`, so a new operation cannot join without a decision.
2. **Why these four are safe.** `build_plan()` reads from the mix state only
   `MixState::bus` (the monitor outputs and the pan law), which
   `SetMonitorBus` changes; it is not on the list. Mute, solo, solo safe,
   input, monitor mode, automation mode and track punch are all `TrackMix`
   fields that `apply_mix()` writes as Track atomics; no plan field holds
   them (`plan_builder.cpp` reads none; `MidiRouting` is read nowhere in
   the engine). Send values and aux returns are `set_send()`/`set_aux()`
   atomics; the send *layout* (slot, bus) is edit state, changed by
   `AddSend`/`RemoveSend`, not listed. VCA masters are `vca_factor()` into
   the atomics; membership is `SetVca`, not listed. The one plan that
   carries mix values is a plan moving tracks (`fill_track_mix()`,
   ADR-0023 §4); while one is pending `apply_mix()` already defers the mix
   to its adoption, so a skipped rebuild loses nothing.
3. **Call site.** `EngineControlServer`'s Apply path classifies the decoded
   operation; on success a mix-only revision calls `apply_mix()` when the
   mix changed, and skips `show_document()`. Chains (`hosting_->show`),
   inserts and the MIDI budget are still asked as for every edit. A plan
   still pending stays pending: it was built from a document that differs
   only in values it does not hold. A session whose last build failed is
   not rebuilt by a mix move: the failure did not depend on the mix.
   Nothing on the audio thread changes; the atomics path is the existing
   one. `test_mix_only_revision` renders 128 blocks on drivers/fake after a
   mix-only edit and after a full build of the same final document and
   requires them bit-identical.
4. **A rider that leaves** (`forget()`): gain and pan were already restored
   (`apply_gain()` writes both; it now clamps pan through `pan_of()` as
   `apply_mix()` does). Trim has no document value (ADR-0027: session
   state, 0 dB at a Load), so the server keeps, per engine track, the trim
   before an unreleased live trim and its rider; a Release drops it, a
   rider that leaves gets it put back and its trim touch released. A Load
   clears them.
5. **Notice once per fault.** `show_document()` posts the "cannot be
   played" notice only when the build's reason differs from the last one
   said; a successful build, and a Load, clear it. It stays a Notice
   event, as before; only its repetition changes.

## Alternatives rejected
- *Diffing the snapshot before and after* instead of classifying the
  operation: it would need to know every field a plan reads, and gets the
  default wrong (a new field is skipped). The allow-list fails safe.
- *Coalescing rebuilds per pump*: still one build per burst of mix moves
  and a latency added to every edit; the mix never needed a build.
- *Rate-limiting the notice by time*: a wall clock in the control path,
  and a lasting fault would still repeat.

## Consequences
- Acceptance figures (engine bench `measure_mix_move`, ctest `mix_move_bench`,
  label `perf`): 250 `SetMix` on 100 x 200 Rolling build 0 plans; allocations
  per move are gated under 500; the drain time is printed, not gated.
- A new mix-value operation must be listed here and in the table to get
  the fast path; until then it costs a rebuild, as today.
- `engine_control_server.cpp` (over 3 700 lines) grows by a few lines at
  the call site; splitting it is a refactor of its own, not this change.
