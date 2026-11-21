# Plan: ai.tone_match_drums - Tone Match for kick and snare: reach a reference drum sound with visible native plugins

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Research: `brain/research/2026-11-20-drum-tone-matching.md`.
Builds on: `planning/plans/ai.tone_match_plugin.md` (guitar, ADR-0309, PR #1067).
Binds: ADR-0309, ADR-0011 (§3.3 no brands/captures of records), ADR-0004,
ADR-0066 (models: manifest, licence, no silent fallback), ADR-0072, ADR-0165,
ADR-0061. Owner order (2026-11-20): guitar, then snare + kick, then vocal.

Amended 2026-11-21 by `ai.agent_protocol` (ADR-0337, ADR-0338): exposed as ssp `plan.propose(tonematch-drum)` / `analyze.run(tonematch-drum)` (ai.agent_protocol T4); the window flow is unchanged.

## 0. On main today / what the guitar plan gives us

- Guitar plan delivers `sonora-analyze tonematch`, `ToneFeatures`,
  `ChainProposal`, `ChainRenderer`, CMA-ES `ToneSearcher`, the Tone Match
  window. Its contract (PR-A) is not merged yet.
- `StemSeparator`: Drums and Percussive kinds, no Kick/Snare kind.
- Natives a search can drive: `gate`, `transient`, `compressor`, `fet`,
  `eq`, `saturator`, `tube`, `multiband`.

## 1. Goal and user experience  (architect)

Flow (same Tone Match window, opened on a kick or snare track; the class is
chosen by a selector **Guitar | Kick | Snare**, defaulting from the track
name, operator confirms):
1. Drop the reference song. The operator marks a region of 5-30 s where the
   drums play (default: the window suggests the 20 s with most detected
   kick/snare onsets and least other-instrument energy).
2. Isolation "Drums in a mix" (default on): local classical isolation
   (§5 S5d). No network, ever. ML stems (drums stem from htdemucs / Open-Unmix,
   and a drum-piece separator with CC BY-NC weights) are real candidates since
   the owner's personal-use decision (2026-11-20, `ai.neural_models` §1.2):
   offline ONNX Runtime in `sonora-analyze`, per-machine asset, NC label in
   the report and the window. HPSS stays the fallback when no model is installed.
3. No recording step: the source is the **owner's recorded kick/snare
   track** (region selected on the timeline, default the whole clip under the
   playhead's 20 s). Drums are not re-playable like a DI.
4. "Match": progress plus per-feature meters (Attack, Body, Decay, Spectrum,
   Wires/Click, Saturation), green/amber/red against the tolerances.
5. Result: chain of native inserts with visible values,
   Gate -> EQ(pre) -> Transient -> Compressor -> Saturator -> EQ(post);
   A/B loudness-matched (reference hits vs the owner's hits through the
   chain); Apply = one undo step; every knob editable.

Honest promise: the **close-mic kick/snare** character (attack, body,
decay, spectrum, saturation) measured on averaged isolated hits comes within
tolerance. Not reproduced: room, overheads, bleed, mix bus, drum or head
choice, tuning beyond what EQ can fake. Per-feature "residual beyond reach
of the chain" when red (e.g. a kick tuned 15 Hz lower than the owner's).

Metric (48 kHz mono, loudness-normalised per hit, mean of the N cleanest
hits, N default 8, min 4 else "too few clean hits" and exit 1):
| Feature | Measure | Kick tol. | Snare tol. |
|---|---|---|---|
| Attack | 10-90 % rise time; peak-to-50 ms RMS ratio (transient prominence) | 1 ms; 1.5 dB | 1 ms; 1.5 dB |
| Body / fundamental | f0 of the body mode (kick 40-120 Hz, snare 150-300 Hz), its level rel. total | f0 not matched (residual only), level 2 dB | same |
| Sub | 30-60 Hz energy rel. total (kick only) | 2 dB | - |
| Click / wires | kick 2-6 kHz level; snare 2-10 kHz noise level + flatness | 2 dB | 2 dB; 0.05 |
| Ring | snare: narrowband peaks 200 Hz-1 kHz persisting > 80 ms, level | - | 3 dB |
| Decay | T-20 dB of the envelope; T60-like of body band | 15 % | 15 % |
| Spectrum | 1/12-oct long-term spectrum of the hit window, 30 Hz-12 kHz, mean removed, RMS diff | 1.5 dB | 1.5 dB |
| Saturation | crest of the hit; harmonics of the body mode H2/H3 rel. H1 | 1.5 dB; 3 dB | 1.5 dB; 3 dB |
Out of the metric: absolute level, stereo, room tail > 300 ms, ghost notes
and flams (excluded from the hit set), hi-hat bleed.

Out of scope (decision in ADR-0311): sample replacement or triggering. MIDI
and virtual instruments are out by owner decision; an audio-only sample
replacer is feasible without MIDI but it changes the performance's sound
source, needs a free-licensed sample library we do not have, and is a
different product. **Recommended: leave out**; record as follow-up idea
`ai.drum_replace` (not in BACKLOG unless the owner asks). Toms, hi-hat,
overheads, room: out. Naming artists/songs/products: never.

Acceptance: synthetic suite §7 green; Apply is one undo step that restores
the strip bit-exactly.

## Shared core vs drum-specific (decision in ADR-0311)

Generalise by **instrument class**, do not fork:
| Shared core (`plugins/analyze`) | Per class (`InstrumentProfile`) |
|---|---|
| `FeatureSet` = list of named `FeatureFamily` results + validity; strict JSON | which families run, their tolerances, weights |
| `ChainProposal`, `ChainRenderer` (offline real natives), allowed plugin ids from the profile | chain template + searchable params + ranges |
| CMA-ES `ToneSearcher`, cost = sum residual/tolerance | seed rule (guitar: ADR-0072 capture; drums: measured envelope -> gate/transient defaults) |
| Report, verdicts, exit codes, CLI `tonematch --class guitar|kick|snare` | analysis unit: guitar = sustained notes; drums = averaged hits (`HitExtractor`) |
| Loudness normalisation, region, 1/12-oct spectrum, MFCC | isolation: guitar HPSS harmonic; drums §5 S5d |

Families shared by both: spectrum, harmonics, crest. Drum-only families:
`attack`, `body`, `decay`, `click_wires`, `ring`. Profiles are data in code
(one file per class, `profile_guitar.cpp`, `profile_kick.cpp`,
`profile_snare.cpp`); vocal adds one later without touching the core.

Dependency on PR #1067's contract: if ADR-0309's PR-A is **not yet merged**
when this item starts, the architect amends PR-A to the `FeatureSet` +
`InstrumentProfile` shape (default; cheapest). If merged, a refactor PR
`analyze: generalise tonematch by instrument class` lands first (refactor
and feature never share a PR), guitar behaviour bit-identical (golden test).

## 2. Design  (visual-designer)

Extend `docs/design/tone-match.md`: class selector; drum meters; hit strip
(detected hits on the reference waveform, excluded ones greyed); "too few
clean hits" state; no recording step for drums.
Acceptance: every state of the guitar spec plus: class mismatch warning
(kick selected, no low body found), too few hits.

## 3. Contracts and integrations  (architect + plugin-engineer)

PR-A' (contract, small, first): ADR-0311 + headers
`plugins/analyze/include/sonora/analyze/`:
- `instrument_profile.h`: `InstrumentClass {Guitar, Kick, Snare}`,
  `InstrumentProfile` (families, tolerances, chain template, param space).
- `hit_features.h`: `HitExtractor` interface (onsets -> clean hit windows),
  drum family structs; fake (`hit_features_fakes.h`).
- CLI `--class` flag; report gains `class` and `hits_used`. Contract test
  `analyze_tonematch_class_contract`.
Reserved: **ADR-0311** (instrument classes, drum metric, isolation, no
replacement). ADR-0310 stays the guitar predictor. **No protocol change**
(104; 105 autosave, 106 assistant): UI spawns the analyzer, Apply uses
existing insert/param operations. No session-format change.
Acceptance: contract test green in micro build; `tools/pre-pr.sh` ADR check.

## 4. DAW core  (rt-engineer)

N/A - source is an existing take; Apply uses existing grouped operations;
nothing reachable from `Session::process()`.

## 5. Plugins, DSP, host  (dsp-engineer)

- S2d `hits`: onset detection (spectral flux, existing `common/dsp` onset
  code if present else new), hit windowing 0-400 ms (kick) / 0-300 ms
  (snare), cleanliness score (no other onset within the window), averaging.
- S3d `drum families`: attack, body (f0 by peak pick in band), sub,
  click/wires, ring, decay; `plugins/analyze/src/drum_features_*.cpp`.
- S4d `profiles`: kick and snare profiles: params gate threshold/attack/hold,
  transient attack/sustain, compressor threshold/ratio/attack/release,
  pre/post EQ 4 bands each, saturator Drive/Mode; renderer allow-list adds
  `gate|transient|compressor`.
- S5d `isolation`: Percussive HPSS stem -> class band (kick LPF 150 Hz +
  2-6 kHz click band kept on onset coincidence; snare BPF 150 Hz-10 kHz) ->
  onsets classified by low/high energy ratio; only hits passing the class
  test are used. `--isolate ml` uses the `StemSeparator` ORT backend
  (`ai.neural_models` G2) when it is on main and a model is installed, and
  exits 1 "drum stem model not installed" otherwise (never a silent
  fallback, ADR-0066). The MVP (PR-B') order is unchanged: HPSS first; the
  `ml` slice S5d-ml (S, med, sonnet) joins PR-B' only if G2 has merged, else
  it is a follow-up PR. The result JSON and window show "NC model: <name>"
  when an NC model took part.
- Searching on the owner's track region (not a DI): the owner's hits go
  through the chain, the reference hits are the target.
- RT: none; applied plugins keep their CPU classes.

## 6. UI  (ui-engineer)

S6d in `ui/tone_match/`: class selector, hit strip, drum meters, timeline
region as source instead of DI recording; reuse the guitar window code.

## 7. Tests  (tester)

Synthetic, no hardware (label `analyze`):
- Generator (seeded, free): kick = pitched sine sweep body (60->45 Hz) +
  noise click + sub; snare = 200 Hz body mode + ring partials + filtered
  noise wires. Owner side = dry hits; target = dry hits through the native
  chain with **known** params. Search reaches all features green, params
  within 0.1 normalised or metric-equivalent.
- One test per feature: vary only transient attack -> Attack; EQ low shelf
  -> Sub/Body level; gate hold/release -> Decay; EQ high band -> Click/Wires;
  EQ narrow peak -> Ring; saturator Drive -> Saturation. Monotonic and
  recovered, others within tolerance.
- Mix robustness: target + synthetic bass, guitar, hi-hat, cymbals at -6 dB;
  isolation on; error <= 1.5x tolerance.
- Honest failure: target with body f0 15 Hz lower -> Body red with
  residual, exit 0. Too few hits -> exit 1 message.
- Guitar golden unchanged after generalisation.
- Budget timed (`timing`, RUN_SERIAL). Suite < 60 s with `SONORA_DSP_QUICK=1`.

## 8. QA  (tester)

CLI on synthetic files; UI view-model unit tests per §2 state. Owner's ear
in `planning/FINAL-ACCEPTANCE.md` (coordinator adds the line from the PR
body): ABX on 10 synthetic kick/snare targets (pass >= 7/10 prefer or cannot
tell) plus 3 references of the owner's choice, judged qualitatively.

## 9. Quality checks

ASan nightly on analyze; RT audit confirms no RT code added; search time and
memory in the PR; files < 500 lines (one file per family/profile);
review focus: no name lists, no network, strict parsers, guitar unchanged.
Docs: `docs/user/tone-match.md` drums section.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`, ADR-0066.

## 11. Dependencies and order

Starts after guitar PR-B (ai.tone_match_plugin MVP) merges. 3 PRs:
1. PR-A' contract (S1d) [or the refactor PR if ADR-0309 contract merged].
2. PR-B' analyze drums = MVP (S2d-S5d + S7d): CLI `--class kick|snare`.
3. PR-C' UI (Dd + S6d + docs), after guitar PR-C and PR-B'.

| Slice | Agent | Diff | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1d contract | plugin-engineer | M | high | opus | feat/tonematch-drums-contract | main | analyze/include, ADR-0311, test |
| S2d hits | dsp-engineer | M | med | sonnet | feat/tmdrums-b/hits | PR-A' | analyze/src/hit_* |
| S3d families | dsp-engineer | L | med | sonnet | feat/tmdrums-b/features | PR-A' | analyze/src/drum_features_* |
| S4d profiles | plugin-engineer | M | med | sonnet | feat/tmdrums-b/profiles | PR-A' | analyze/src/profile_*, chain_renderer* |
| S5d isolation | dsp-engineer | M | med | sonnet | feat/tmdrums-b/isolate | PR-A' | analyze/src/drum_isolate* |
| S7d tests | tester | M | med | sonnet | feat/tmdrums-b/tests | PR-A' | analyze/tests/test_tonematch_drums_* |
| Dd design | visual-designer | S | low | haiku | feat/tmdrums-ui/design | main | docs/design/tone-match.md |
| S6d UI | ui-engineer | M | med | sonnet | feat/tmdrums-ui/window | PR-A' | ui/tone_match/** |

Integrator: plugin-engineer (PR-B'), ui-engineer (PR-C').
PR titles: "analyze: tonematch kick/snare classes (ADR-0311)";
"ui: Tone Match kick and snare (ai.tone_match_drums)".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Process recorded audio or replace with samples? | process the owner's recording only; replacement out (ADR-0311), idea `ai.drum_replace` |
| Drum-level ML separation | allowed for personal use (2026-11-20): htdemucs drums stem first; LarsNet weights are CC BY-NC (verified, research §2) but its repo has no licence: no code from it enters the repo; we need an ONNX file without its code, or run it as an external tool. Weights are a per-machine asset, never in git or a public image. Researcher: is an export or paper-based reimplementation possible |
| Kick vs snare classification wrong in a dense mix | hit strip shows used hits; operator can exclude hits by click |
| Body f0 differs (drum tuning) | not faked by pitch tools; reported as residual |
| Room/overheads in reference | out; window says so |
| Snare bottom/top mic | treated as one summed track |
| Which params searchable | §5 S4d list; never output beyond loudness match |
| Tolerances wrong for the ear | starting values in ADR-0311, tuned from FINAL-ACCEPTANCE |
| Search too slow | cap 400 evals, QUICK 60, "stopped at budget" |
| Guitar contract shape | amend PR-A before merge (default) else refactor PR first |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done; owner ABX line in FINAL-ACCEPTANCE
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
