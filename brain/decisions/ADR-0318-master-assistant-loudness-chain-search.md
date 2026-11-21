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
- Default target -12 LUFS / -2 dBTP (the bounce default); presets -14/-1,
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
| `sonora` (default, = bounce default) | -12 LUFS | -2 dBTP |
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
