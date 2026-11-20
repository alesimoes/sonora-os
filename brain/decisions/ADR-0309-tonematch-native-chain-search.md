# ADR-0309: Tone Match reaches a reference tone by searching native chain parameters

- Status: Accepted (contract, slice S1 / PR-A). PR-B (features, renderer,
  CMA-ES search, isolation, command) amends the Status when it lands.
- Date: 2026-11-20
- Plan: `planning/plans/ai.tone_match_plugin.md`
- Research: `brain/research/2026-11-20-guitar-tone-matching.md`
- Composes with: ADR-0011 §3.3/§3.4/§4.1/§5, ADR-0004, ADR-0046 (exit
  codes), ADR-0066 (classical default, no silent model fallback), ADR-0072
  (capture suggestion = the seed), ADR-0165 (HPSS isolation). Reused by
  ADR-0311 (kick/snare), and by the Vocal Glue (ADR-0312), mix-balance and
  master passes for the proposal shape.

## Summary

- The operator's own DI is rendered offline through a chain of our own
  native processors (`eq -> saturator -> amp[capture] -> cab[IR] -> eq`);
  a gradient-free search (CMA-ES, population 12, <= 400 evaluations, 60
  under `SONORA_DSP_QUICK`, fixed seed) moves the chain's parameters until
  the measured features match the reference region's. The result is a
  `ChainProposal` of ordinary inserts with visible values, applied by the
  UI as one undo step with existing operations. Nothing hidden.
- Method (a) capture choice is the seed; (b) search is the method; (c) a
  neural predictor is the follow-up `ai.tone_match_predictor` (ADR-0310),
  warm start only; (d) a capture trained from a reference is refused: a mix
  has no paired DI, and it would capture someone else's record (§3.3).
- **No protocol change** (stays 104), **no session-format change**: the UI
  spawns `sonora-analyze tonematch` like `ui/beat` and reads its JSON.

## 1. Command

```
sonora-analyze tonematch <ref.wav> --region S:E --di di.wav
               [--class guitar|kick|snare] [--isolate none|hpss|ml]
               [--out report.json]
```

Exit 0 report written (red verdicts included: an honest failure is a
result), 1 the pass failed (`ml stem model not installed`, a class without
its profile), 2 usage, 130 cancelled. Until PR-B, the stub exits 1
`tonematch: not implemented`. The region is 5-30 s. The reference file name
is echoed verbatim, never parsed or matched against any list. No network.

## 2. Features and metric (`tone_features.h`)

On a loudness-normalised 48 kHz mono sum of the region. Wire shape:
`FeatureSet` = list of named families, each a list of named values of fixed
length with a `valid` flag, checked by a registry (`feature_registry()`).
An invalid value is never judged (the report shows it invalid, never a
silent zero).

| Family | Value (length) | Metric | Green tolerance |
|---|---|---|---|
| spectrum | fine_db (80, 1/12 oct from 80 Hz) | RMS diff, means removed | 1.5 dB |
| timbre | mfcc (26: mean 1-13 then std 1-13) | Euclidean | 2.0 |
| harmonics | levels_db (6: H2..H7 rel. H1) | max abs | 3 dB |
| harmonics | odd_even_db (1) | abs | 2 dB |
| harmonics | slope_db_per_10db (1) | abs | 2 dB/10 dB |
| dynamics | crest_db (1) | abs | 1.5 dB |
| dynamics | onset_sustain_db (1) | abs | 1.5 dB (no row in the plan; set like crest) |
| dynamics | decay_ms (1) | relative | 20 % |
| fizz | flatness (1) | abs | 0.05 |
| fizz | level_db (1) | abs | 2 dB |

Verdict per row: green <= 1x tolerance, amber <= 2x, red beyond. Search cost
= sum of family weight x distance / tolerance. Starting values, tuned from
the owner's ABX (`planning/FINAL-ACCEPTANCE.md`).

## 3. Instrument classes (`instrument_profile.h`)

A profile is data: families, tolerances, weights, chain template (allowed
plugins, in order), searchable params with ranges (the processors' own
descriptor ranges; stepped choices rounded). The core never branches on the
class. Guitar is defined here; `Kick` and `Snare` are named so the CLI and
report are final, and refused with a message naming ADR-0311 until their
profiles land. Searchable for guitar: saturator drive/shape/mode/focus/tone,
amp input, the eq's four bells (freq, gain); never Output (loudness match).
With no capture installed the amp slot is dropped and the report says
`no captures installed`.

## 4. Proposal and seams (`chain_proposal.h`, `tone_search.h`)

`ChainProposal` = ordered steps `{target track|new_aux|bus, target_id,
plugin_id, params[{id,value}], capture_id?, ir_id?, send_db?}` plus
per-row residuals `{family, value, distance, tolerance, verdict, note}`.
Valid only against the caller's allow-list (the profile's chain template;
another pass passes its own). Interfaces: `ChainRenderer` (latency
compensated, same length as the DI), `FeatureExtractor`, `ToneSearcher`,
`SearchProgress` (per evaluation; polled cancel). Fakes in
`tone_search_fakes.h`.

## 5. Report (`tonematch_report.h`)

Keys: pass, schema, class, reference, region_start_s, region_end_s,
isolate, captures_installed, evaluations, budget, stopped_at_budget,
hits_used (drums; 0 for guitar), message, reference_features,
result_features, proposal. Strict parsers everywhere: unknown key, wrong
length, unknown family, foreign plugin, inconsistent verdict are refused
with a message.

## Amendments to the plan's contract (recorded here, decided in PR-A)

1. The plan named a flat `ToneFeatures` struct. `ai.tone_match_drums` asked,
   if this contract had not merged yet, for the `FeatureSet` +
   `InstrumentProfile` shape instead; it has not, so the contract is born
   generic: a registry of families, one per-class profile, one parser.
   ADR-0311 adds the drum families (attack, body, decay, click_wires, ring)
   and the kick/snare profiles without touching the core.
2. The CLI and the report carry `--class` / `class` and `hits_used` now,
   so the drums slice changes no wire shape.
3. `ChainProposal` steps may target a new aux or a bus with a send level,
   and validation takes an allow-list instead of the fixed
   `eq|saturator|amp|cab`, so Vocal Glue (ADR-0312) and the mix/master
   passes reuse the type rather than adding a second proposal.

## Consequences

- PR-B fills the seams; no header here changes for guitar.
- Nothing here is reachable from a `process`; the applied plugins keep
  their CPU classes.
