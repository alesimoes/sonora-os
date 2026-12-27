# ADR-0318: The Master Assistant reaches a loudness target with a visible native master chain

- Status: Accepted (contract, slice S1 / PR-A). PR-B (diagnosis, renderer,
  search, planner, command) and PR-C (window, bounce rule) amend the Status
  when they land.
- Date: 2026-11-20
- Plan: `planning/plans/ai.master.md`
- Research: `brain/research/2026-11-20-ai-mastering.md`
- Composes with: ADR-0011 §3/§3.5/§4/§5, ADR-0004, ADR-0038 (plans),
  ADR-0045, ADR-0046 (mastering pass, exit codes), ADR-0066 (models),
  ADR-0072 (reference matching), ADR-0309 (search pattern and shared
  types). ADR-0319 is reserved for the predictor follow-up.

## Summary

- `sonora-analyze master` diagnoses the session's master render, then
  searches the parameters of a chain of our own native processors on the
  Master strip (`eq -> multiband -> imager -> mastering`) until loudness,
  true peak and spectral balance land inside the tolerances, with the crest
  loss as a hard constraint. The result is an ADR-0309 `ChainProposal`
  applied as one ADR-0038 plan (one undo step). Nothing hidden, no network.
- Default target -12 LUFS / -2 dBTP (the bounce default when this was
  decided; the Bounce window opens at -9 since 2026-12-08, this target did not
  move); presets -14/-1,
  -16/-1, -23/-1 and Custom (-30..-6 LUFS, -3..-0.1 dBTP).
- One stage owns loudness: with an assistant chain on the Master, bounce
  normalisation is off and disabled unless the operator overrides it.
- No protocol change, no session-format change.

## 1. Boundary

The assistant acts only on the Master chain and on loudness. A problem the
master cannot fix without harm (a 1/3-octave band more than 6 dB off the
curve, low-end side louder than mid, negative correlation) is reported as
"fix in the mix" with an offer to open Mix Balance; no track is touched
(`needs_fix_in_mix`, `master_diagnosis.h`).

## 2. Target (`master_target.h`)

| Destination | Integrated | Ceiling |
|---|---|---|
| `sonora` (default) | -12 LUFS | -2 dBTP |
| `streaming` | -14 | -1 |
| `album` | -16 | -1 |
| `broadcast` (EBU R128) | -23 | -1 |
| `custom` | -30..-6 | -3..-0.1 |

A preset holds exactly its row (other figures are `custom`). The spectral
target is a 27-band 1/3-octave curve (40 Hz-16 kHz), shape anchored on
500 Hz-2 kHz: Sonora's curve (ADR-0046 refined) or the operator's
reference file, spectrum only, its name echoed verbatim and never
identified. The target is stored in the plan's notes and the session's
existing bounce target.

## 3. Metric and tolerances (`MasterTolerances`, `master_residuals`)

Integrated +-0.5 LU; true peak <= ceiling; band deviation <= 1.5 dB each in
125 Hz-8 kHz, <= 3 dB outside, RMS <= 1.0 dB; crest loss <= 6 dB at -12 or
louder, <= 4 dB below; gain reduction on the quiet excerpt <= 1 dB;
correlation >= 0.2 and not below input - 0.1; mono-sum loss <= 3 dB per
band 60 Hz-8 kHz. Verdicts use ADR-0309's green/amber/red bands; the
ceiling and the correlation floor are met-or-not rows. Out of the metric:
genre, arrangement, per-instrument balance, codec overs, any artist or
product reference.

## 4. Report (`master_diagnosis.h`, `master_report.h`)

`MasterReport` (schema 1, strict JSON): target, curve source, diagnosis
before and after (ADR-0046 scalars + 1/3-octave bands, deviation, mono-sum
loss, low-end side, quiet GR; an unmeasurable band is `null`), the chain
(`ChainProposal`, plugins `eq|multiband|imager|mastering`, every step on
the Master strip), the cost (GR peak/average, crest and LRA before/after,
turn-down at the destination), `matched_ab_gain_db` for the mandatory
loudness-matched A/B, fix-in-mix flag and reason, evaluations and
"stopped at budget". Settings and figures, never audio.

## 5. Method and seams (`master_search.h`, `master_fakes.h`)

(a) ADR-0046 rules are the seed; (b) CMA-ES over ~20 bounded parameters,
real processors rendered offline, is the method (population 12, <= 300
excerpt renders, 40 under `SONORA_DSP_QUICK`, fixed seed), then one
whole-song verification with at most one +-1 dB gain fix; (c) a neural
predictor is the follow-up `ai.master_predictor` (ADR-0319), warm start
only; (d) end-to-end neural mastering is refused (not a visible chain;
ADR-0011 §4.1, ADR-0066).

The seams reuse ADR-0309's `ChainProposal`, `FeatureResidual`, `Verdict`,
`SearchProgress` and population. A master is stereo, so `MasterRenderer`
and `MasterMeasurer` take a `StereoBuffer`; the real renderer (S3)
generalises the tonematch renderer so one class implements both seams (no
fork). `master_search_cost` is infinite past the crest limit: weights
cannot buy loudness with crest. Honest failure: the best chain that
respects the limit, with the red rows and their reason.

## 6. Planner and command

`MasterAssistantPlanner : model::PlanSource` builds the plan on
`StripKind::Master`, replacing a previous assistant chain, keeping foreign
inserts; the console's auto-level off and ceiling set mark the chain as
the loudness owner for the Bounce window. In this slice it refuses with
"not implemented". `sonora-analyze master <mix.wav> [--target-lufs N]
[--ceiling N] [--curve sonora|<ref.wav>] [--region S:E] [--quick]
[--out r.json]`, exit codes as ADR-0046; the stub exits 1 with
"master: not implemented".

## 7. Data and licences

No model or dataset ships with this pass. If a target curve or a training
set for ADR-0319 is ever derived from non-commercial (NC) material, it
follows the licence amendment (PR #1075, `planning/plans/ai.neural_models.md`
§1.2 once merged): personal use on the owner's machine only, labelled NC, never
committed or shipped.

## Consequences

- PR-B fills the seams behind the same headers; PR-C binds the window to
  the report JSON. A changed report field is a schema bump.
- The chain's CPU is the sum of existing classes; the planner refuses a
  chain over the Master budget (eco modes first).

## 8. Implementation notes (PR-B, `sonora-analyze master`)

Decisions taken while filling the seams; none changes a field of the report.

- **One renderer.** `tonematch::NativeChainRenderer::render_planar()` renders N
  channels and knows eq, saturator, amp, cab, multiband, imager and mastering;
  the mono tonematch `render()` is a one-channel call of it. The Master
  Assistant's `NativeMasterRenderer` adds the gain-reduction meter: the signal
  into the console is rendered again through the same console with the
  compressor at 1:1, the saturator at 0 % and the ceiling at 0 dBTP, and the two
  are compared in 50 ms RMS blocks (peak = worst block, average = mean).
- **The search sees an excerpt, the target is the song.** A candidate's loudness
  and band deviations are the excerpt's result moved by what the untreated mix
  differs by (whole song minus untreated excerpt), so "on target" means the
  whole song. The pipeline verifies on the whole song afterwards: crest limit
  re-checked (console gain lowered 1 dB at a time, at most 8, until it holds),
  then one bounded +-1 dB loudness correction kept only if the crest limit
  still holds and the miss shrinks.
- **Always a chain that respects the crest limit.** A level-only chain (no
  limiting unless the mix already exceeds the ceiling) is among the candidates,
  so the cost is never infinite for every candidate. Neutral steps are pruned
  before verification (a bell at 0 dB, a multiband at 1:1, an imager at 100 %).
- **Seed.** An analytic first guess at third-octave resolution (cuts where the
  mix is above the curve, boosts below, mono bass when the low-end side is
  high, compression only when PLR > 14 dB), then three gain calibration steps.
  The ADR-0046 rule table is not used as the seed: its octave resolution is
  coarser than the metric. Its curve is the Sonora curve's source (ten knots,
  held equal by a test).
- **Level beyond the console.** The console's gain is +-12 dB; a larger move
  spills into the eq's output (+-24 dB), both ahead of the limiter.
- **Dense mixes.** PLR below 8 dB (ADR-0046's threshold) sets `fix_in_mix` with
  the reason "already dense": nothing is left to trade for loudness. The chain
  is still reported, and the crest row's note says the mix itself is dense.
- **The planner proposes nothing on `fix_in_mix`** (it refuses with the
  reason). It removes the inserts a previous plan added, found by the
  `kMasterAssistantTag` suffix in the insert's plugin name, keeps foreign
  inserts (named in the notes) and places the chain after the last of them, so
  the console stays the last stage.
- **Loudness owner.** `master_loudness_owner()` (header-only, pure): the last
  active Master insert is a tagged mastering console, not bypassed, with a
  ceiling and auto-level off. The Bounce window (PR-C) reads it.
- **A/B match.** `matched_ab_gain_db` is `-|after - before|` (integrated LUFS of
  the two whole-song renders): always a turn-down of the louder side.
- **Additive field.** `MasterSearchRequest::quiet` carries the quiet excerpt
  rendered apart, so its gain reduction is its own; the fakes ignore it.

## 9. Closing the plan bar (PR-D)

What PR-B left as "UNMET PLAN BAR" (§8), decided and built; none changes the
contract's fields except the two optional report keys below.

- **Seed: both, by cost.** ADR-0046's rule table is a seed again, next to the
  analytic third-octave one. `build_rules_seed()` runs `suggest_mastering()` on
  the whole mix and maps its console values by parameter id (shelves, bells,
  compressor, saturation, width); the eq, multiband and imager start neutral
  (the table has no word on them) and the level move, ceiling and auto-level
  are the analytic seed's. Both are calibrated (gain, at most 3 corrections).
  The one whose calibrated chain costs less is searched; ties and a table that
  cannot read the mix keep the analytic one. When at least 6 generations of
  budget remain (the full 300, never QUICK) the two race: 2 generations each,
  the better best chain continues. Costs compare as the search does (finite
  first; when the crest limit makes both infinite, the sum of the distances
  over the tolerances). `MasterSearchRequest::alt_seed`, `MasterSearchResult::
  seed_used` and the report's optional `seed` key ("analytic" | "rules") say which
  won. The table is data the command loads (`rules_locator.h`, shared with
  `mastering`); with no table the search says so on stderr and runs the
  analytic seed alone.
- **Search space.** The multiband (threshold -40..-6 dB, ratio 1:1..3:1, attack
  10..100 ms, release 100..800 ms, per band) and the imager (width low 0..100 %,
  mid and high 85..115 %, both crossovers) are searched in every run, from a
  neutral start if the seed found no reason. A step that ends neutral is
  pruned before it is rendered or reported, so a chain that needs neither is as
  cheap as before.
- **Master CPU budget.** ADR-0011 §3.5 has a class for the whole console (D)
  and none for a strip. The Master's budget is **1.5 x class D: 600 us p99.9,
  1200 us max** per block (quantum 128, 48 kHz, stereo): the console, the
  assistant's other three stages (class A + B + A: 100 / 250 us) and one more
  class B processor; not a second class C stage. Each Sonora insert counts at
  its class (`master_cpu.h`, held equal to every `quality.json` by
  `test_analyze_master_cpu`); a third-party insert cannot be costed and is named
  as not counted. `MasterAssistantPlanner` refuses a chain whose cost with the
  inserts that stay (the previous assistant chain does not count) is over the
  budget: "the chain would cost the Master X us (p99.9) and Y us (max) per
  block, over its budget ... remove or bypass <the heaviest insert>". The check
  comes after the slot check. Eco modes are not switched on automatically: the
  stages the assistant adds have none that changes their class (the console
  already runs the saturator at eco), so the refusal names what to remove.
  The budget is a default the owner may change (one constant).
- **A crushed mix is a red verdict.** A mix with peak-to-loudness under 8 dB
  gets a row `crest_mix` in the report, a pass/fail row like the true peak's
  (distance = the shortfall under 8 dB, tolerance 1e-6): red, with the note
  "the mix is already crushed (crest X dB, peak to loudness Y dB ...): no master
  chain can give that back; fix it in the mix". `crest_loss` (what the chain
  costs) stays as it was, green when the chain costs nothing. `fix_in_mix` stays.
  The row is added after the search (not in `master_residuals`): it is a fact
  about the input, the same for every candidate, and a weight of 1e6 would only
  stop the search from ever converging.
- **Dense: apply when only the level moves.** §8 refused every dense mix. Re-read:
  what is unsafe on a mix with no dynamics left is taking gain reduction and
  crest from it, not changing its level or tone inside the headroom. A report
  that is fix-in-the-mix for density alone (`dense_mix`, optional report key,
  set by the pipeline when no other condition holds) is now applied when the
  chain's gain reduction is at most 0.5 dB and its crest loss at most 1 dB,
  with a plan note "Dense mix: this chain only changes the level by X dB and the
  tone; ... no dynamics are traded". A dense mix whose chain would limit, and
  any mix that is fix-in-the-mix for another reason (a band 6 dB off, the low
  end wider than the mid, negative correlation), is refused as before, with the
  reason.
- **Work, not time.** A ctest holds what a run renders (counted by a wrapping
  renderer: renders and audio seconds, at most the budget in excerpts plus the
  whole-song verification), never a wall clock. The wall and CPU time of the full
  300-render budget on 4-minute mixes is measured by `test_analyze_master_search_bar
  long4` (not a ctest entry) and reported in the PR.

## Amendment (2026-12-27): when the search ends, idle steps, the low end

The usability review of 2026-12-27 timed 4 minutes for 20 s of audio. The best
chain came at evaluation 61 of 300; the other 239 improved nothing.

- **Plateau.** The search ends after 6 generations in a row that do not lower
  the best cost by 0.02. In a Python model of the search (200 seeds, a fake
  world that needs about 90 evaluations) a limit of 3 generations stopped 63
  runs short, 5 stopped 13 and 6 stopped 6. `stopped_at_budget` is false then.
- **Work per evaluation.** The loud excerpt is 15 s (was 30), the quiet one is
  still 10 s, and there is one worker per candidate (12, was 8). The whole-song
  verification is unchanged. No wall time was measured for this change.
- **Idle steps.** After the search the multiband, the imager and each EQ bell
  are rendered once without; what costs at most 0.1 more, all together, is
  removed. A mono bass asked for by the diagnosis stays.
- **Low end.** `--low-end keep|more|curve`. `keep`, the default on the Sonora
  curve, takes the mix's own bass at and below 125 Hz as the target where it is
  over the curve, up to 4 dB, and never lets the console's low shelf cut.
  `more` adds 2 dB of weight on top. `curve`, the default on a reference,
  follows the curve both ways. The report has the optional key `low_end`.
