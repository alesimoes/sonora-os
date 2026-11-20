# ADR-0315: Mix Balance proposes visible eq/multiband settings that balance a mix

- Status: Accepted (contract, slice S1 / PR-A). PR-B (features, search,
  targets, planner, command) amends the Status when it lands.
- Date: 2026-11-20
- Plan: `planning/plans/ai.mix_balance.md`
- Research: `brain/research/2026-11-20-mix-balance-ai.md`
- Composes with: ADR-0011 §3.5/§4.1/§4.6/§5, ADR-0038/0045 (planner, one
  undo), ADR-0046 (exit codes), ADR-0066 (classical default, no silent
  model fallback), ADR-0072 (reference loader), ADR-0309 (proposal shape,
  seams, verdict bands). ADR-0316 is held for a role-classifier model.

## Summary

- `sonora-analyze mixbalance` measures the operator's tracks and their sum
  offline, compares the bus with a target (our own genre curve, or the
  operator's reference file), and proposes **ordinary `eq` and `multiband`
  inserts** appended after each strip's existing chain, per track and on
  the mix bus. The UI shows them as a diff and applies them through the mix
  planner as one undo step. Nothing hidden; every knob is editable.
- Honest label: "analysis + optimisation". Classical DSP measures; a
  gradient-free search (ADR-0309's CMA-ES core) moves visible parameters.
  No model, no network, no download in the MVP; a role classifier is the
  ADR-0316 follow-up and, when missing, the pass says "role model not
  installed, using rules".
- **No protocol change** (stays at main's version) and **no session-format
  change**: the UI spawns the analyzer like `ui/beat`; Apply uses existing
  insert/parameter operations.

## 1. Command (`mix_balance_report.h`)

`sonora-analyze mixbalance --tracks manifest.json [--target GENRE|auto]
[--reference ref.wav] [--region S:E] [--out p.json]`. Exit 0 report written
(amber/red verdicts included), 1 failed, 2 usage, 130 cancelled. Until PR-B
the stub exits 1 with "mixbalance: not implemented".

## 2. Features and metric (`mix_balance_features.h`)

On the region, 48 kHz, bus normalised to -23 LUFS:
- bus long-term spectrum in 8 fixed bands (20-60, 60-150, 150-400, 400-1k,
  1-2.5k, 2.5-6k, 6-12k, 12-20k Hz), distance tilt-free (means removed,
  max |difference|): green each band <= 2 dB, mean abs <= 1 dB;
- masking per (masker, maskee, ERB band): 41 bands of one ERB-number each
  (Glasberg & Moore 1990), a maskee within 6 dB below its masker with both
  active is contested; sparse cells `{masker, maskee, band,
  contested_fraction, contested_db}`, symmetric reading after Ronan et al.
  Green when the worst cell of a non-leader track drops by >= 3 dB, or to
  the cleared floor (0.5 dB) when it started within 3 dB of it;
- band dynamics: P95-P10 of the 400 ms band level, green <= 3 dB from the
  target's range;
- crest: broadband within 2 dB of target, never reduced by more than 4 dB;
- loudness: bus integrated loudness held within +-0.5 LU (output trim).
A value that cannot be measured is invalid, never 0. Verdict bands are
ADR-0309's (green <= tolerance, amber <= 2x, red beyond).

## 3. Targets (`mix_balance_target.h`)

`plugins/analyze/data/mix_targets.json` (PR-B): schema, `provisional`,
`sources[{name, licence}]`, `curves[{genre, spectrum_db[8], dynamics_db[8],
crest_db}]`. Genres: rock, pop, acoustic, electronic, hip-hop, jazz,
speech, flat; `auto` resolves to the nearest curve and is never stored.
The loader refuses a licence other than our own, CC0 or CC-BY (NC sets such
as MUSDB18 and MedleyDB are excluded), measured curves without sources, a
duplicate genre and a table without `flat`. Until measured, the table is
the Flat + pink-tilt family marked provisional, and the report carries
`target_provisional`. A genre the table lacks is refused, never swapped.

## 4. Proposal, limits and seams (`mix_balance_proposal.h`, `mix_balance_search.h`)

`MixBalanceProposal = {leader, tracks[{track_id, steps}], bus steps,
residuals, diff}`; each strip's chain is an ADR-0309 `ChainProposal` whose
steps target that strip, allow-list `eq|multiband`. Hard limits, checked
on the values (a proposal outside them is invalid, not costly): per-track
eq cut <= 6 dB, boost <= 3 dB, at most 3 gain bands plus a high-pass; bus
eq |gain| <= 3 dB, at most 4 bands; at most one eq and one multiband per
strip; multiband ratio <= 2.5:1 and |make-up| <= 4 dB everywhere; the
leader (starred track) is never cut. The 4 dB per-band gain-reduction
ceiling depends on the audio and is the search's constraint.

Seams: `MixRenderer`, `MixFeatureExtractor`, `MixBalanceSearcher`, reusing
ADR-0309's `SearchProgress` and `MonoBuffer`; budget 180 s for 40 tracks x
4 min (20 s quick), fixed seed. Fakes in `mix_balance_fakes.h`.

## 5. Report

Keys: pass, schema, target, target_provisional, reference, region_start_s,
region_end_s, evaluations, stopped_at_budget, message, before, after,
proposal. Strict parsers: unknown or missing key, wrong band count,
non-finite number, unlisted track in a cell, a target that disagrees with
`reference`, a proposal beyond the limits are refused.

## Boundary with the master pass

Mix Balance acts on tracks and the mix bus up to, not including, the master
insert slots; it never targets a LUFS or a ceiling and never inserts a
limiter. The master pass runs after it and re-analyses.

## Amendment asked of ADR-0309 (decided here: none needed)

The plan foresaw generalising `ChainRenderer` to N summed inputs. Instead
`ChainMixRenderer` composes it (one call per strip, sum, one call for the
bus), so ADR-0309's interface and its PR-B renderer serve both passes
unchanged. `ChainProposal` is reused as is.

## Consequences

- PR-B fills the seams and ships the provisional table; no header here
  changes for it.
- Nothing here is reachable from a `process`; the applied plugins keep
  their CPU classes, and the limits cap the added CPU at one multiband per
  strip.
- Out of scope: gain/pan/send moves, reverb/delay, automation, stereo
  width, any LUFS target, cloud calls, brand or artist names.
