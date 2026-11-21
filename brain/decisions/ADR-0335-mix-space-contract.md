# ADR-0335: Mix Assistant ambience contract (sub-roles, space styles, hard limits)

Status: Accepted (contract), 2026-11-21. Plan: `planning/plans/ai.mix_space.md`
(PR B). Research: the dense rock/metal mix anatomy note (#1141). ADR-0336
(Claude ops `choose_space_style` / `set_space_param`) builds on it in PR C.

## Summary

The ambience planner of `ai.mix_space` (Guitar/Keys Space, Drum Plate, Drum
Big Space, Vocal Double, per-piece parallel) is built on one small header,
`engine/control/include/sonora/mix_space.h`, version
`kMixSpaceContractVersion = 1`:

- `SubRole` (Kick, Snare, Tom, Overhead, Room, LeadVocal, BackingVocal,
  RhythmGuitar, LeadGuitar) and `sub_role_of(name)`, whole-word keyword
  matching on the track name. `Role` is unchanged; a miss falls back to the
  plain role behaviour with a note.
- `SpaceStyle` (id, name, decay, pre-delay, size, low/high cut, width, wet,
  gated) and the `SpaceStyleSource` seam. PR C reads styles from the
  `ai.presets_agent` library; tests use a table fake
  (`engine/control/tests/mix_space_fakes.h`). Names are our own.
- `SpaceProposal` / `SpaceReturn` / `SpaceSend`: the planner's summary of
  the steps it emits, in dB per source and per return.
- `SpaceLimits` (defaults from plan section 1: send <= -10 dB, source power
  sum <= -8 dB, return low cut >= 150 Hz, >= 250 Hz when bass or kick feeds
  it, bus gain in [-12, 0] dB) and `validate_space(proposal, limits,
  styles)` returning every `SpaceViolation`, including bass/kick sends to a
  Plate or Big Space return (`SpaceKind`; bass is kept dry or short, so a
  return of kind Other, a short room, may take it above the 250 Hz floor),
  a return whose kind disagrees with its style's (`KindMismatch`), unknown
  style ids and non-finite values. The kind is fail-safe: a return left
  `Unset` takes its style's kind (each `SpaceStyle` carries one: Tight Room
  and Slap and Echo Other, Warm Plate Plate, Wide Hall and Dark Chamber Big
  Space), and with no style known it refuses bass and kick.

## Decisions

1. **No new model Operation.** Buses, sends and inserts are already plan
   steps (ADR-0252); the `operations.h` variant list is untouched.
2. **Limits are the planner's, never the model's.** Any style id or value a
   reply carries (ADR-0336) passes `validate_space` before it becomes a step;
   a violation drops the step and becomes a plan note.
3. **Validate a summary, not the op list.** Decoding levels from `AddSend`
   members would tie the limits to the op encoding; the planner builds the
   `SpaceProposal` beside the plan from the same values.
4. **No wire change here.** The style argument on `mix.plan.propose`
   (ADR-0307) is decided in ADR-0336 with the ops.
5. **Independent of the planner split (PR A).** The contract adds new files
   only (`mix_space.h`, `mix_space.cpp`); `mix_planner.cpp` is not touched,
   so the refactor stays a separate PR before PR C.

## Consequences

- A contract change bumps `kMixSpaceContractVersion` and amends this ADR.
- Consistent with the proposal-only pattern of ADR-0309/0315/0318: settings
  for ordinary processors, shown and undoable, nothing hidden.

## Amendment 1 (2026-11-21, PR C): contract version 2

- `SpaceRule::NoTrack`: `validate_space` flags a `SpaceSend` with track id 0
  instead of merging it into another source's power sum. The enumerator is
  new, so `kMixSpaceContractVersion` is 2.
- `sub_role_of` tests the guitar words before the vocal "double"/"dbl"
  words: "Gtr Dbl" is a rhythm guitar, not a backing vocal.
- The library (`LibrarySpaceStyles`, `sonora/mix_space_plan.h`) sets every
  style's kind; none is Unset.
- Still open: ranges in `SpaceLimits` for decay, pre-delay and width (a
  version 3 amendment); until then the planner maps them into Sonora
  Reverb's own parameter ranges.
