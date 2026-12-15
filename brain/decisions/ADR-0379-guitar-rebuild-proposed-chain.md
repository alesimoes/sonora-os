# ADR-0379: Guitar Rebuild proposes a chain of ordinary inserts and aux layers, applied through mix.plan.apply

Status: Accepted (plugin-engineer for the architect, 2026-12-15; plan
`planning/plans/guitar-spectral-rebuild.md`). Owner request, 2026-12-15.

## Summary

- §1: Metal guitars recorded already distorted have no DI, so Tone Match
  (ADR-0309) does not apply. Guitar Rebuild does not add a DSP plugin: an
  analysis pass (`sonora-analyze guitar-rebuild`) measures the guitar and a
  reference and proposes a corrective AS EQ on the guitar strip plus parallel
  aux layers (AS EQ band-pass and notch -> AS Saturator -> AS Imager), each fed
  by a send, every value visible and editable afterwards.
- §2: Apply reuses `mix.plan.apply` (ADR-0307). No new command and no
  protocol version: the existing path already applies AddBus, AddSend and
  AddInsert members as one Compound, one undo step, with the stale-revision
  refusal.
- §3: The proposal is plain data, `contracts/api/include/sonora/api/guitar_rebuild.h`,
  JSON schema `sonora.guitar_rebuild/1`, with the tolerances below.
- §4: Alternatives rejected: a fused single plugin, the multiband plugin per
  layer, a dedicated engine command.

## Context

Tone Match fits a clean DI to a reference. Here the source is the distorted
take itself, so the only levers are spectral balance and added parallel
layers. The owner's working manual experiment was exactly that: corrective EQ,
a saturated body layer, a saturated and slightly widened presence layer with a
notch near 3.3 kHz. The plan makes the pass fill in that template.

## Decision

### §1 A proposed chain, not a plugin

The chain is built from inserts that already ship and are already tested
(AS EQ, AS Saturator, AS Imager), on aux buses the mixer already has. The
operator sees every value, can bypass or tweak any of them, and the CPU cost
is that of plugins in their declared classes (ADR-0011 §3.5): no new class.

### §2 Apply is mix.plan.apply

Checked against main on 2026-12-15:

- `MixPlanApply` (contracts/api/include/sonora/api/mix_assist.h) carries
  opaque `model/op_codec.h` members; the engine
  (`engine/control/src/mix_assist_commands.cpp`, `MixAssistService::prepare_apply`)
  decodes them into one `model::Compound` and applies it as the
  ModelRequest Apply an interface would send: one History step, undoable as
  one, refused with `kMixPlanStale` when the session moved past
  `base_revision`.
- The model has `AddBus`, `AddSend`, `AddInsert` and `SetInsertParams`
  (common/model operations.h), and the parallel and space planners already
  build an aux with its sends and its processor through exactly those
  members (`planner_detail::AuxBuilder`, engine/control mix_planner_common.h).

So the existing path can create aux buses and sends in one undo step. Guitar
Rebuild adds only the proposal type; `mixassist.guitar_rebuild.apply` from the
plan is not created. Consequences for the other slices:

- S3 (engine) writes the translation proposal -> `model::Plan` /
  members (corrective EQ insert on the target strip; per layer AddBus,
  AddSend at `send_db`, AddInsert of AS EQ, AS Saturator and, when width is
  not 100 %, AS Imager) beside the planners, reusing `AuxBuilder` and the
  plugin catalog, off the audio thread. Up to 4 layers stay well under
  `kMaxMixPlanMembers` (256).
- The recording guard ("stop the take first") is not visible in
  `prepare_apply`; S3 checks whether the model Apply already refuses while a
  take records and adds the refusal there if not, so every mix.plan.apply
  gets it, not only Guitar Rebuild.
- S5 (UI) shows the proposal from the analyser's JSON and sends one
  `apply_mix_plan_request`.

### §3 The proposal and the tolerances

Regions (window meters, Hz): low 80-150, body 150-500, low_mid 500-1200,
presence 1200-3500, bite 3500-5000, fizz 5000-9000 (warning meter, a
ceiling). A measure is the loudness-normalised level per region, side minus
mid per region, mud index (energy 200-500 Hz relative to 1-4 kHz), harsh index
(narrow-resonance peak-to-smoothed ratio 2-5 kHz with the 5-9 kHz fizz ratio)
and crest factor.

The decoder checks shape, caps and ranges and never clamps: the target within
+/-6 dB of the current level per region, at most 6 EQ bands (20 Hz-20 kHz,
+/-12 dB, Q 0.1-10), at most 4 layers with unique names, band 20 Hz-20 kHz
non-empty, notch -12..0 dB, drive 0..24 dB, send -60..+6 dB, width 0..130 %,
at most 16 notes.

Acceptance criteria the analyser's solver must meet after the offline render
(S2): every region within +/-1.5 dB of target, fizz at most +3 dB over it and
never above the reference; mud index <= reference + 1 dB; harsh index <=
reference + 1 dB and no new resonance more than 4 dB above the smoothed curve
in 2-5 kHz; integrated loudness within +/-0.5 LU of before; mono correlation
below 300 Hz >= 0.8. Width only on the presence layer, at most 130 %.

The JSON reader is a small strict one private to contracts/api
(`src/json_lite.*`): sonora_api depends on common/base only (ADR-0007 §1).

### §4 Alternatives rejected

- **A fused native plugin.** Hides the values, adds a new CPU class and a new
  DSP surface to test; the owner may veto this default after listening (plan §8).
- **The multiband plugin on one aux.** Does not match the owner's working
  experiment; stays available by hand.
- **A dedicated `mixassist.guitar_rebuild.apply` command.** Would duplicate
  the Compound, stale check and undo of mix.plan.apply (§2) and cost a
  protocol version for nothing new.

## Consequences

- No protocol bump for this slice. The analyser, the engine translation and
  the window build on `guitar_rebuild.h` and the existing apply.
- `fake_rebuild_proposal()` (`contracts/api/testing`)
  is the fixed proposal interface and engine tests use until the analyser exists.
- HPSS of a dense mix is an approximation of a guitar stem; the window says so.
