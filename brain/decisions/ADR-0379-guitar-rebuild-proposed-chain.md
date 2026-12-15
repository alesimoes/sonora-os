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
  JSON schema `sonora.guitar_rebuild/2` (§5), with the tolerances of §5.
- §4: Alternatives rejected: a fused single plugin, the multiband plugin per
  layer, a dedicated engine command.
- §5 (amendment, owner 2026-12-15): fine detail. Analysis at 1/96 octave or
  finer, 80 Hz-10 kHz, guitar bus only. An automatic closed loop corrects the
  worst deviation, renders through the real plugins, measures, and repeats
  until within tolerance or the filter precision is exhausted. Schema
  `sonora.guitar_rebuild/2`. AS EQ's narrowest bell (Q 18, about 1/12.5
  octave) cannot follow a 1/96-octave curve, so a matching filter (FIR
  curve copy) is the stage that closes the fine residual; bells stay the
  visible broad correction. Fizz (5-9 kHz) never ends more than the
  user's tolerance (default 1.5 dB) above the target.
- §6 (amendment, owner 2026-12-15, supersedes §1's "no DSP" and §5's
  matching-filter stage): the core is an OFFLINE spectral match. The guitar
  bus is rendered, a per-bin gain curve (FFT 131072 at 48 kHz, 0.37 Hz per
  line) is fitted in a closed loop and applied offline, and the result lands
  on a new audio track, the original kept and muted, one undo step. No
  latency, no PDC, no real-time constraint. Bells are only a preview. A
  real-time plugin on the same core is a possible later step.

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

Superseded in part by §5: the per-region numbers below are now the window's
summary only, fizz is a ceiling at target + the user's tolerance, and the
decoder caps are §5's.

Acceptance criteria the analyser's solver must meet after the offline render
(S2): every region within +/-1.5 dB of target, fizz never above target +
tolerance (§5); mud index <= reference + 1 dB; harsh index <=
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

### §5 Fine detail and the closed loop (amendment, owner 2026-12-15)

**Resolution.** The guitar bus (the only source) and the reference are
measured as long-term average spectra, loudness-normalised, on a fixed
log grid 80 Hz-10 kHz at 96 to 288 points per octave
(`guitar_rebuild_curve.h`; 669 points at 1/96, cap 2048). A 1/96-octave
step at 80 Hz is 0.58 Hz wide, finer than the 0.73 Hz bin of a 65536-point
FFT at 48 kHz, so the analyser uses at least 131072 points (0.37 Hz) and
averages long windows (Welch, 50 % overlap, over the whole chosen region).
The six regions stay as summary meters.

**Closed loop.** Measure; find the largest deviation of the fine residual
(target minus result) or the strongest resonance; place or adjust one
correction there; render the whole proposed chain offline through the real
plugins; measure again. Stop when `rebuild_within_tolerance` holds
(`within_tolerance`), when no remaining correction improves the residual by
0.05 dB (`precision_exhausted`), or when the chain is full
(`band_cap_reached`). The proposal reports the iteration count, the stop
reason and the predicted curve; the residual is target minus predicted.

**What the bells can do.** AS EQ (plugins/native/eq) has a high-pass, a
low-pass, two shelves and four bells per insert; bell Q is 0.1-18. Q 18 is a
bandwidth of about 0.08 octave (1/12.5 octave): a feature narrower than that
on a 1/96-octave curve cannot be followed by a bell; a bell placed on it
also moves its neighbours. Caps: 40 bands packed into at most 8 AS EQ inserts
(32 bells), Q up to 18.

**Therefore the matching filter is the default fine stage**, not only a
fallback: after the bells take the broad shape greedily (largest deviation
first, at most 32), a matching filter, a linear-phase FIR copying the
remaining residual curve (`RebuildProposal::match_filter`, same grid,
+/-60 dB cap, the analyser clamps it to +/-6 dB), closes what the bells
cannot. That processor does not exist yet: it is its own item, own CPU class
(ADR-0011), with latency reported to the host. Until it lands the loop runs
bells only, and on real material it will usually stop at
`precision_exhausted` with the residual shown; the window then says the
result is outside tolerance and does not call it matched. (§6 replaces this
filter by the offline match.)

**Apply is never blocked by the verdict** (owner, 2026-12-15: "apply it
anyway"). `rebuild_within_tolerance` is the reported verdict: the window
shows within/outside, the stop reason and the residual, with a clear
warning when outside, and Apply stays enabled. The contract refuses only a
proposal that claims `within_tolerance` while its own prediction fails the
check.

**Tolerances** (`rebuild_within_tolerance`, owner: the result lands within):
the user's tolerance T (0.25-6 dB, default 1.5, `tolerance_db`) (owner, 2026-12-15:
an exact 0 dB is not reachable, so there is a tolerance, chosen in the
window, refused outside its range): every fine point 150 Hz-5 kHz within
+/-T of the target; every point 5-9 kHz at most T above the target (any
distance under it is fine); mud and harsh indices at most
1 dB over the reference's; loudness within +/-0.5 LU of before; mono
correlation below 300 Hz at least 0.8. Mud, harsh, loudness and mono keep
fixed limits: they measure a different thing than spectral distance, and
a loose spectral tolerance must not loosen them.

**Window.** A plain spectrum view, three curves: reference (target), yours
(current, then predicted), remaining difference; plus the six summary
meters, the iteration count and the stop reason. No elaborate graph.

Unverified: that a +/-1.5 dB fine tolerance is reachable with bells plus a
+/-6 dB FIR on real distorted guitars, and that HPSS gives a usable fine
target from a dense mix. Measurement for the researcher: run the loop on
three freely licensed metal multitracks with stems, target taken from the
mix vs from the guitar stem, report the fine residual and the stop reason.

### §6 The offline spectral match (amendment, owner 2026-12-15)

Supersedes §1 where it says no DSP is added, and §5's real-time matching
filter. The owner asked for a process that "reduces each line of the
spectrum", not an EQ.

**Where it runs.** Offline, like pitch editing (ADR-0143, ADR-0360: render a
copy, keep the original, one Compound, one undo) and render in place
(ADR-0051). The guitar bus is a bus, so it is not a region a `sample.edit`
verb can work on: the analyser bounces the guitar bus to a file through the
existing offline bounce (ADR-0305, stems to files ADR-0223), with every
insert on the bus's source tracks and none after the bus.

**The core (neutral module `common/spectral_match`, ADR-0008 §1).** Whole-
file analysis of the bounce and of the reference (HPSS side-weighted, §3).
Per-bin gain G[k] in dB on the FFT grid, N = 131072 at 48 kHz (0.37 Hz per
line; N scales with the rate, 65536-1048576 allowed). G is applied as one
FIR built by frequency sampling: minimum phase by default (no pre-ringing on
palm mutes), linear phase as an option with its N/2 delay trimmed so the
render stays aligned; offline overlap-save, any length, so no latency and
no eco mode. G is regularised: limited to -24..+12 dB, outside 25 Hz-16 kHz
faded to 0 dB over half an octave (Range, below), and its fine structure kept only where the
long-term averages are stable (the analyser smooths G where the reference's
bin-to-bin variance over time is high), because a gain at 0.37 Hz on a
moving harmonic spectrum otherwise rings.

**Range (amendment, owner 2026-12-15, full range).** Measured on the
owner's mix, the match acted only over 80 Hz-9 kHz: the loop judged
80 Hz-10 kHz, its target came from the contract's 80 Hz-10 kHz display
grid (flat gain outside), the deviation was tapered to none below 90-130 Hz,
and each fine band was clamped to the region limit of +/-6 dB (fizz asked
+14.8 and got +6). The match now has its own target on a 1/96-octave grid
from 25 Hz to 16 kHz, untapered and unclamped, faded to 0 dB over half an
octave outside it; the loop judges every line of that range. A band where
the reference or the bus is more than 50 dB under its own peak, or a line
where the bus is more than 60 dB under its peak, has nothing to match: it
keeps flat gain and is reported. G stays -24..+12 dB; every line whose
wanted gain lies past a limit is reported with the gain it asked for, its
frequency and the gain it got: per line in the sidecar (schema
`sonora.spectral_match/2`), as runs in the proposal's notes (no wire
change). The proposal's curves and `rebuild_within_tolerance` stay on the
80 Hz-10 kHz grid.

**Closed loop.** Measure the reference and the render (and from the second
pass on, the render plus the layers rendered through the real plugins);
update G by the residual on the bins; render; measure; repeat until
`rebuild_within_tolerance` holds or 50 passes, stop reason reported. The
tolerances of §5 hold; fizz is a ceiling at
target + T. Offline, every pass is an FFT
convolution of the bounce, seconds not minutes (assumption, below).

**Storage.** Apply places `Audio Files/<name>_NN.wav` (exclusive create,
synced) on a new audio track "Gtr Match" (name editable) whose output is
the guitar bus's output; the guitar bus is muted; the aux layers of §1 are
fed from the new track. Beside the WAV: `<name>_NN.spectral.f32` (G per
bin, float32 LE, N/2+1 values) and `<name>_NN.spectral.json` (schema
`sonora.spectral_match/2`: sample rate, N, phase, the bus id, the
reference name only as echoed text, the loop's iterations and residual, the
matched range, the floor, the capped lines and the runs left flat).
Re-opening the window on that track loads G and refines it from a fresh
bounce of the bus: matched audio is never matched again. The proposal
carries the file names in `RebuildRender` (contract, this amendment).

**Apply.** One `mix.plan.apply` (§2): AddTrack, AddSource, AddRegion, mute
the guitar bus, AddBus/AddSend/AddInsert for the layers. Refused while a
take records. `mix.plan.apply` carries the AddSource
paired with its PlaceRegion under ADR-0307's 2026-12-15 amendment; never
two undo steps.

**Alternatives rejected here.** A real-time per-bin plugin (the previous
message's design): latency of N/2 (0.68 s at N=65536) needing PDC, an
eco mode and an RT audit for a result that is decided once per mix; kept as
a later step on the same core. Process Selection through one insert
(ADR-0087): it renders in real time through a hosted insert, which needs
that plugin first, and works on a track region, not a bus. A bell chain as
the core (§5): Q 18 is about 1/12.5 octave, it cannot follow per-bin detail;
it stays a preview.

Unverified (researcher): (a) loop time per pass on a 4-minute stereo bounce
at N=131072; (b) audible ringing of minimum vs linear phase at 0.37 Hz
resolution on palm-muted riffs, measured as pre/post-echo energy around
transients; (c) whether the result meets the fine tolerance on three freely
licensed metal multitracks.

## Consequences

- No protocol bump for this slice. The analyser, the engine translation and
  the window build on `guitar_rebuild.h` and the existing apply.
- `fake_rebuild_proposal()` (`contracts/api/testing`)
  is the fixed proposal interface and engine tests use until the analyser exists.
- HPSS of a dense mix is an approximation of a guitar stem; the window says so.
- §6: a new neutral module `common/spectral_match`; the proposal gains
  `RebuildRender` and `match_gain` (display of G); the original bus is
  kept, muted, and comes back with Undo: the plan's undo restores the
  SetBusMix (`common/model/src/plan.cpp`), the default mix for a bus
  without a mix entry (2026-12-15).
- §5: schema /2 replaces /1 (no proposal was persisted, nothing to migrate).
  A matching-filter processor is a new item; until it lands, fine tolerance
  is reported, not reached, on most real material.
