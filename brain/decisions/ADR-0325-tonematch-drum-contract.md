# ADR-0325: Tone Match Drum - kick/snare features and profiles, hits, plugin state, Voice asset, card, report

Status: Accepted (contract; slice D0, 2026-11-20, from the approved plan
`planning/plans/ai.tone_match_drums_neural.md`, architect sign-off
2026-11-20).

Builds on: ADR-0309 (FeatureSet registry, InstrumentProfile, CMA-ES
baseline), ADR-0323 (neural model asset, session storage, progress and
report), ADR-0324 (cases and tiers), ADR-0321 (training block, NC), ADR-0046
(exit codes), ADR-0066 (`sonora-analyze`, no silent model fallback),
ADR-0011 §3.3/§5. Method: ADR-0326. Real-time scope: ADR-0327. Research:
`brain/research/2026-11-20-neural-drum-tone-match.md`,
`2026-11-20-drum-tone-matching.md`.

Amended by: ADR-0400 section 2 (a kit a user cuts from a file on their own
machine is user data; what Sonora ships or fits still never contains audio cut
from a record).

## Summary

Kick and snare become Tone Match classes with a plugin of their own, **Tone
Match Drum**: Shape (our fixed DSP, fitted values as ordinary parameters)
-> Timbre (a `.nam` session asset, ADR-0323) -> + Voice (a synthesised
one-shot blend, **reserved**: types only until the owner's veto window
closes, ADR-0327 §3) -> trim EQ -> output/mix. The contract adds eight drum
feature families to the ADR-0309 registry, the kick and snare profiles
(data), per-case gates, the `HitMap` and `HitExtractor` seam, the plugin
state with 32 stable parameter ids and a stage status report, the Voice
asset (`<sha>.voice.json` + `<sha>.wav`), the card's `tonematch_drum` block,
the trainer argument vector, the drum report, and a `sonora-analyze
tonematch-drum` stub. No protocol change (107 stays held by
ai.tone_match_neural), no session-format change beyond ADR-0323's asset dir,
nothing reachable from a `process`.

## Context

The owner wants kick and snare reproduced from his reference songs as a
final product with a neural model at the centre (plan §0). ADR-0311 (the
native-chain drum match, PR-A') was reserved but never opened; per the
plan §11.2 its contract travels in this PR: the drum families, the
profiles and the hit seam are the same types the CMA-ES baseline needs.
ADR-0311 stays reserved for that item's method text (no replacement,
classical isolation) and must not contradict ADR-0326.

## Decision

### 1. Features, profiles, gates, hits (`plugins/analyze/include/sonora/analyze/`)

- `tone_features.h` registry gains `attack {rise_ms, prominence_db}`,
  `body {f0_hz, level_db}`, `sub {level_db}`, `click_wires {level_db,
  flatness}`, `ring {level_db}`, `decay {t20_ms}`, `hit_spectrum {fine_db:
  104 bands of 1/12 oct from 30 Hz}`, `saturation {crest_db, h2_h3_db[2]}`.
  The guitar grid starts at 80 Hz and would miss a kick's body and sub.
- `drum_features.h`: `drum_families(cls)`, `drum_tolerances(cls)` (the
  drums plan §1 table = mode M) and `drum_gates(cls, mode, voice)`:
  M Approximate (table unchanged), S Matched (spectrum 1.0 dB, attack
  0.5 ms / 1.0 dB, body 1.5 dB, sub and click 1.5 dB, decay 10 %, crest
  1.0 dB, H2/H3 2 dB), C Exact capture (S plus spectrum 0.5 dB, decay 5 %,
  ESR 0.03). Body f0 (3 %) is gated only in S/C **with Voice**; otherwise it
  is `residual_only`: reported, never a pass.
- `drum_profiles.h`: `kick_profile()`, `snare_profile()`; chain `gate -> eq
  -> transient -> compressor -> saturator -> eq`, ranges from the natives'
  descriptors. `instrument_profile()` keeps refusing kick/snare until the
  drum extractors land (D1/PR-B'), so no drum search runs on guitar measures.
- `hit_features.h`: `Hit {onset_s, peak_db, used, reason}`, `HitMap {cls,
  window_ms (kick 400, snare 300), hits}`, strict JSON (schema 1; an unused
  hit carries its reason, a used one none; onsets increase), the
  `HitExtractor` interface, `kMinCleanHits = 4`, `kDefaultCleanHits = 8`.

### 2. Voice asset (`plugins/native/tonematch_drum/.../voice_asset.h`) - reserved

`<session>/assets/tonematch/<sha>.voice.json` (schema 1: class, 48 kHz,
length <= 1 s, 1-32 modes {freq_hz, amp, decay_ms}, noise band, transient,
`wav_sha256`) and its render `<wav_sha>.wav` (48 kHz mono float). Both
content-addressed beside the `.nam`; the state's paths must equal the
content address. Never audio cut from a record (ADR-0011 §3.3).

### 3. Plugin state (`sonora/tonematch_drum/plugin_state.h`)

`{"version":1, "class", "timbre"?: ADR-0323 asset, "voice"?: Voice asset,
"params": {...}}`. 32 stable ids: input, Shape (amount, gate threshold/
range/release, transient attack/sustain, compressor threshold/ratio/
attack/release, four bells freq/gain, saturator drive), `timbre_variant`
(off/auto/feather/eco), Voice (blend default 0, sensitivity, delay,
polarity), `aligned`, four trim bands, output, mix. Strict parse: out of
range, non-integer step, unknown key, newer version, hostile path and a
blend > 0 without a voice are refused, never clamped. `latency_samples()` is
0 unless `aligned` (1.5 ms look-ahead, rounded at the session rate).
`stage_report()` returns Shape/Timbre/Voice with active and the reason
shown when inactive; `kVoiceAvailable = false` until D4 merges.

### 4. Card `tonematch_drum` block (`card_drum.h`)

Beside ADR-0323's `tonematch` block: `class`, `hits_used` (>= 4),
`separators: [{id, licence}]` (a drum isolation chains a stem and a piece
separator; none in capture, at least one in mix), `voice_sha256`?, `blend`
(0..1; > 0 needs a voice). NC from any separator forces the `tonematch`
block's `licence_label` to `personal_non_commercial`.

### 5. Command and trainer (`tonematch_drum.h`)

`sonora-analyze tonematch-drum <ref.wav> --class kick|snare --region S:E
--track owner.wav [--print print.wav] [--mode ...] [--isolate hpss|ml]
[--voice on|off] [--budget fast|best] --session DIR [--out report.json]`;
a stub (exit 1) until D1d. Trainer: `tools/train.sh drumtone --class --mode
--owner-hits --reference-hits --owner-audio --reference-audio
[--print-audio] --baseline --voice --budget --good-enough --out`
(`drum_trainer_args()`); a print only in capture, Voice never in mix.
Progress: ADR-0323's line, `FitPhase` gains `shape`, `timbre`, `voice`.

### 6. Report

ADR-0323's neural report object plus `class`, `hits_used`,
`hits_excluded`, `voice_enabled`, `voice`?, `blend`. Refused: guitar,
fewer than 4 hits, a blend without a voice, a voice with Voice off, an
invalid voice asset, and everything the neural report refuses (tier beyond
the case, kept neural without beating the baseline).

### 7. Fakes

`tonematch_drum/fakes.h` (state, voice, voice asset, card block),
`hit_features_fakes.h` (hit map, `FakeHitExtractor`),
`tonematch_drum_fakes.h` (trainer lines with/without Voice, reports).
Contract tests: `native_tonematch_drum_contract`,
`analyze_tonematch_drum_contract`, `analyze_cli_tonematch_drum_stub`.

## Rationale

Extending ADR-0323 keeps one asset dir, one progress schema and one report
reader for guitar and drums. Shape as plugin parameters (not a separate
asset) makes it automatable and visible, like every native. The Voice types
land now so the state and card are final and a later D4 does not migrate
sessions; the stage stays dark until the owner's veto window closes.

## Consequences

- ADR-0311, when written, documents the native-chain method only and
  reuses these types.
- `FitPhase` has three more values; a guitar reader never sees them.
- Sessions with Tone Match Drum hold up to four kinds of asset in
  `assets/tonematch/`; D2b adds `.voice.json` and `.wav` to the session copy.

## Alternatives rejected

- A drum-specific report schema: two readers for one window.
- Shape as a fitted asset file: invisible values, not automatable.
- Storing a cut of the reference as the Voice: ADR-0011 §3.3, ADR-0326 §4.
