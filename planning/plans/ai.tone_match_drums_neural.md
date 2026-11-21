# Plan: ai.tone_match_drums_neural - Kick and snare Tone Match as a final product: neural fit at the centre

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Amends: `planning/plans/ai.tone_match_drums.md` (ADR-0311 reserved) the way
`planning/plans/ai.tone_match_neural.md` (ADR-0323/0324, PR #1088) amended the
guitar plan. Research: `brain/research/2026-11-20-neural-drum-tone-match.md`,
`2026-11-20-drum-tone-matching.md`, `2026-11-20-neural-tone-match.md`,
`2026-11-20-open-models-licences.md`.
Binds: ADR-0004, ADR-0011 §3.3/§3.5/§4/Amendment 3, ADR-0061, ADR-0066,
ADR-0069, ADR-0111, ADR-0309, ADR-0311 (reserved), ADR-0321, ADR-0323,
ADR-0324, ADR-0008 §1.

Owner, 2026-11-20: drums and guitar are critical in a mix; the acceptance test
is reproducing guitar **and drum** sounds in the style of the metal / nu metal
/ hard rock / alternative records the owner picks ("the owner's reference
songs"; no artist, band, song or product name ever enters the repo,
ADR-0011/ADR-0004). Kick and snare are a final product with a neural model at
the centre, not only the ADR-0311 CMA-ES search.

Amended 2026-11-21 by `ai.agent_protocol` (ADR-0337, ADR-0338): exposed as ssp `plan.propose(tonematch-drum)` / `analyze.run(tonematch-drum)` (ai.agent_protocol T4); the window flow is unchanged.

## 0. What changes, in one paragraph

The drum product becomes a native plugin, **Tone Match Drum**, on a kick or
snare track, with three stages fitted offline to the reference and run in real
time: **Shape** (our fixed DSP: gate/expander, transient, compressor, EQ,
saturation - parameters fitted by gradient through a differentiable twin,
verified in C++), **Timbre** (a feather WaveNet `.nam` stage fitted with
hit-synchronous unpaired losses, the guitar machinery of ADR-0324 re-aimed),
and **Voice** (an audio-triggered blend of a one-shot *synthesised* from the
reference's averaged hit by a differentiable modal+noise+transient model; the
only stage that can supply a body pitch, mode or decay the owner's drum does not
have). The ADR-0311 CMA-ES chain over the natives stays as baseline (score to
beat), warm start (Shape starts from it) and fallback (Apply native chain).
Voice is presented to the owner as a decision (§1.4); it does not block
Shape+Timbre. The PR-B' "analyze drums MVP" stops being a deliverable to the
owner; it stays an internal milestone and the baseline.

## 1. Goal and user experience  (architect)

### 1.1 What "reproduce the reference kick/snare" means - the technical truth

The sound of a close-mic kick/snare on a record = drum, head, tuning, mic,
processing, and very often a blended or replacing sample. Our source is the
owner's recorded kick/snare track (drums are not re-playable like a DI).

| Character | From processing (Shape+Timbre) | Needs Voice | Recoverable from a mix? |
|---|---|---|---|
| Attack shape, transient prominence, click/beater | yes | helps | yes (high band, clean hits) |
| Spectrum balance, saturation, crest | yes | - | yes, minus mix-bus colour |
| Body level, sub level | yes (level) | - | body yes; sub contaminated by bass |
| Body f0 / tuning, extra modes, head ring | **no** (EQ only fakes emphasis) | **yes** | f0 yes; ring partly |
| Decay length | shorter: yes (gate/expander); longer: no | yes | contaminated by room/reverb |
| Snare wires level and colour | partly (EQ, transient) | yes | yes in 2-10 kHz, but hats/cymbals bleed |
| Room, overheads, reverb, mix bus | out | out | not separable from the hit; out of the metric |

Isolation from a mixed song (§5 D1c): htdemucs drums stem (ORT, per machine,
licence-label "unclear/NC" per the licences note) -> drum-piece separator when
installed (LarsNet CC BY-NC weights through **our own** ONNX export path, or
another per-machine NC/unclear model; no code without a licence enters the
repo) -> hit classification -> only clean hits (no other onset, no cymbal
crash, no bass note onset in the window) averaged, N >= 8 default, min 4.
HPSS + band split is the fallback and caps the tier at Approximate. Limits,
said in the window: overheads/room/reverb leak into decay and low end; a hit
overlapping a crash or bass note is excluded, never averaged; blast-beat or
double-kick passages often leave too few clean kick hits (the window suggests
another region).

### 1.2 Cases, promises and tiers (same tier names as ADR-0324)

| Case | Input | What can be equal | Tier | Gate (region, 48 kHz, per-hit loudness-normalised, mean of clean hits) |
|---|---|---|---|---|
| **C - Capture** | raw kick/snare + the processed version of the **same hits** (the owner's own session: raw track + its mixed print) | the processing chain: sample-level | **Exact capture** | ESR <= 0.03 on held-out 20 % of hits; 1/12-oct spectrum <= 0.5 dB; attack <= 0.5 ms; T-20 <= 5 % |
| **S - Isolated stem** | the reference's own close-mic kick/snare stem or multitrack | character per §1.1 rows "yes"; with Voice also f0/modes | **Matched** | spectrum <= 1.0 dB; attack 0.5 ms / 1.0 dB; body level 1.5 dB, f0 within 3 % **with Voice** (residual without); sub 1.5 dB; click/wires 1.5 dB; decay 10 %; crest 1.0 dB; H2/H3 2 dB |
| **M - Mixed song** | the owner's reference song | approximation | **Approximate** | ADR-0311 tolerances unchanged |

- Below a gate, the feature row drops one tier and says why ("Body pitch:
  reference 52 Hz, your kick 61 Hz - only Voice can reach it", "decay
  contaminated by room: bleed -12 dB"). Below M: **Not reached**; the plugin
  keeps the best of {neural, native chain}; never claims a match.
- No ESR in S/M (no aligned truth): "exact" is per-hit distribution level.
  The help text says it. Case C is promoted in the UI.
- With Voice on, the row says how much comes from the blend (blend %), so the
  owner knows what is his drum and what is the fitted voice.

### 1.3 Flow (Tone Match window, class Kick | Snare; spec amended)

1. Insert **Tone Match Drum** on a kick or snare track (class from the track
   name, operator confirms). Window opens from the editor.
2. Drop the reference; optional second zone "Processed print of the same
   hits" -> case C. Else S/M by a detector (drum-dominance + kick/snare
   piece score) with override "This is a mix".
3. Region 5-30 s, suggested (most clean hits, least other energy); hit strip
   with used/excluded hits; click to exclude.
4. Source: region of the owner's track (default 20 s under the playhead).
5. **Match**: Baseline (ADR-0311 CMA-ES) -> Shape fit -> Timbre fit ->
   (Voice fit, if enabled) -> Verify through C++. Progress with phase, ETA,
   live meters (Attack, Body, Sub, Click/Wires, Ring, Decay, Spectrum,
   Saturation), Cancel (keeps best so far if it beats baseline), "Stop when
   good enough" (default on).
6. Result: tier badge, per-feature rows, neural vs chain score, blend %.
   A/B/C: reference hits / owner hits through the plugin / native chain,
   loudness matched, played as a looped hit sequence and in context.
7. Real-time controls on the plugin (all automatable): Input, Shape amount,
   Timbre (model; eco switch), Voice blend (0 % default when Voice is not
   confirmed), Voice sensitivity, Aligned (lookahead; off = 0 latency), 4-band
   trim EQ, Output, Mix.
8. Save: assets in the session (ADR-0323 storage); "Save as Drum Tone preset".
9. "Apply native chain instead" (ADR-0311 Apply, one undo step).

Out of scope: naming any artist/band/song/product; cloud; toms, hi-hat,
overheads, room; MIDI output or input; a sample library; storing any audio of
the reference (only sha256; the Voice one-shot is synthesised from fitted
parameters, never cut from the record); stereo kick/snare models.

### 1.4 Decision for the owner (does not block): Voice = audio-triggered blend

The owner put MIDI and virtual instruments out. Voice is neither: it is audio
in, audio out, triggered by onset detection on the owner's own track inside
one plugin, like a transient designer with a resonator. Option record:

| Option | Cost | Risk | Reaches |
|---|---|---|---|
| (c0) no Voice (the ADR-0311 decision) | 0 | low | Matched only when the owner's drum is already close in tuning; body f0/modes always residual |
| (c1) **Voice: synthesised one-shot, blended, audio-triggered** (recommended) | L (synth fit in `training/`, RT trigger + voice player) | med: false/missed triggers on bleed; phase with the close mic | f0, modes, ring, longer decay; the usual production practice for these genres |
| (c2) one-shot cut from the reference record | M | high: stores record audio (ADR-0011 §3.3 "no captures of records"), bleed baked in | rejected |
| (c3) the owner's own one-shot library, triggered the same way | S on top of c1 | low | owner's samples; allowed as an input to c1's player |

**Default: c1 is built** (contract room in D0, implementation last, group
D4). ADR-0311's "replacement out" is amended for this narrow case by
ADR-0326. Recorded in the handoff under "waits on the owner" as a veto: if the
owner refuses, D4 is dropped and Voice blend stays absent; Shape+Timbre are
unaffected. Voice is a **blend** (default 0 % until the fit sets it), never a
silent replacement: the owner's performance is always in the signal.

### 1.5 Product acceptance (for `planning/FINAL-ACCEPTANCE.md`)

- [ ] S/M: for each of the owner's reference songs (at least 3, metal / nu
      metal / hard rock), kick and snare reach the tier the case allows; the
      owner rates "same kick/snare character?" >= 4/5 in a blind A/B in
      context (full mix with the owner's drums processed vs the reference
      region), recorded without song names.
- [ ] C: three of the owner's own raw/print pairs reach **Exact capture**;
      ABX 16 trials each not distinguishable (p > 0.05).
- [ ] The window's residual text matches what the owner hears (owner tick).
- [ ] With Voice: blend triggers on every played hit of a 2-minute take of the
      owner's (no audible miss or double on review), and the trigger never
      fires on hi-hat/cymbal bleed at the default sensitivity.
- [ ] Fit within budget (§3.4); cancel leaves the session untouched.
- [ ] Session reload restores the sound bit-exactly, offline.
- [ ] Missing/corrupt asset: plugin bypassed with a message, recording
      unaffected. Eight instances (4 kick + 4 snare tracks) inside class E or
      eco loads.

Acceptance (plan): §13 checklist; §7 suites green; owner lines above.

## 2. Design  (visual-designer)

Amend `docs/design/tone-match.md` (class selector, hit strip, drum meters,
case chip Capture/Isolated/Mix, tier badge, blend % line, too-few-hits and
class-mismatch states, Voice off/confirm state) and add
`docs/design/tone-match-drum-plugin.md`: compact strip in our own look
(Shape / Timbre / Voice sections), no brand (design-faceplates rule).
Acceptance: every state of §1.3 listed; no brand, artist or song name.

## 3. Contracts and integrations  (architect + plugin-engineer)

Reserved: **ADR-0325** (contract: drum model assets, plugin state, report,
progress - extends ADR-0323 for class kick/snare), **ADR-0326** (method:
Shape/Timbre/Voice fit, cases, gates; amends ADR-0311 "no replacement" for the
blend), **ADR-0327** (amendment of ADR-0011 §4 table and §3.3: real-time
neural DSP allowed for the drum Timbre stage under class E; Voice synth is a
fixed modal+noise+transient player, physical-model family, not a neural net
at run time). Protocol: **none** (106 current; 107 stays held by
ai.tone_match_neural). No session-format change beyond ADR-0323's asset dir.

### 3.1 Architecture (decision for ADR-0326)

| Option | Cost | Risk | Role |
|---|---|---|---|
| (a1) differentiable twin of Shape (gate/expander, transient, comp, EQ, saturator), gradient fit on hit-synchronous losses, warm-started from CMA-ES | M | med (twin drift) | **Shape**: verified by C++ render; parameters are the plugin's own fixed DSP, so drift is caught at Verify, never shipped |
| (a2) feather WaveNet timbre stage, unpaired, per-hit losses (ADR-0324 step 4 with hit-aligned MR-STFT, envelope and feature terms) | M | med-high | **Timbre**: nonlinear spectral/saturation detail beyond Shape; receptive field limits it to short memory (cannot add decay) |
| (b) general timbre/style transfer model (encoder-conditioned, zero-shot) | XL + corpus we do not have cleared | high | **deferred**, joins `ai.tone_embedding` |
| (c1) Voice (§1.4) | L | med | **Voice** |
| (d) per-hit neural model predicting a new hit end to end at run time | XL, class E unknown | high | rejected: an RT generative net per hit misses class E and the ADR-0011 refusal rule; c1 gives the same reach with a fixed player |

Why (a1) here when the guitar plan rejected a differentiable chain: for guitar
the chain's ceiling equals CMA-ES; for drums Shape is our *own* plugin's DSP,
fitted jointly with Timbre and Voice (CMA-ES over ~40 coupled params plus a net
does not converge), and Verify through C++ is the truth.

Pipeline (offline, `training/drumtone/` + `sonora-analyze tonematch-drum`):
1. Hits: owner hits and reference hits (D1c isolation), aligned per hit by
   onset; reference hits averaged into a target distribution.
2. Baseline: ADR-0311 CMA-ES -> score B; seeds Shape.
3. Shape fit (a1); 4. Timbre fit (a2, warm start = identity-distilled base
   model, teacher anchor decays); 5. Voice fit (c1, only if enabled): synth
   parameters to the averaged reference hit, then blend gain/delay/polarity
   fitted jointly with 3-4 on the residual.
6. Verify through the C++ plugin path (`neural-render` + Shape + Voice
   player), score features; keep the best of {neural, chain}; write report +
   cards. Case C replaces 3-5's unpaired losses by paired ESR + MR-STFT.

Real time: Shape (fixed DSP), Timbre (`common/dsp/neural` feather, class E,
eco LSTM 1x16 always produced), Voice player (onset detector + preallocated
one-shot buffer, polyphony 2 with release, no alloc). Offline: PyTorch in
`training/` (venv, no docker on the owner host; pinned lock, ADR-0321), ORT
for separation only.

### 3.2 Assets and storage (ADR-0325, extends ADR-0323)

- Same dir and rules as ADR-0323: `<session>/assets/tonematch/<sha256>.*`,
  content-addressed, copied on Save/Save As/backup, missing -> bypass + message.
- Timbre: `.nam` (ADR-0323 subset). Shape: parameters live in the plugin state
  (ordinary parameters). Voice: `<sha256>.voice.json` (synth parameters:
  modes f/amp/decay, noise band envelope, transient TCN-free table rendered
  offline) **plus** its rendered one-shot `<sha256>.wav` (48 kHz mono float,
  <= 1 s) so the RT player only plays a buffer. Card `tonematch` block gains
  `class` (kick|snare), `hits_used`, `separator_ids` + licences, `voice_sha256`,
  `blend`, and NC propagation as ADR-0323.
- Report/progress: ADR-0323 schema + drum features and `phase` values
  `shape|timbre|voice`.

### 3.3 Plugin load (RT rules, as ADR-0323 §3.3)

Parse/validate/build/benchmark on the loader thread; atomic pointer swap of a
fully built {model, voice buffer}; deferred release; eco or bypass on refusal.

### 3.4 Data, compute, time

- Owner host: i7-11800H, 61 GB, RTX 3050 Laptop 4 GB, no docker: venv
  `training/.venv` from the pinned lock; CPU fallback automatic. 4 GB fits:
  feather WaveNet (3 k weights), synth fit (< 1 M params), batch of 64 hits x
  0.5 s; separation runs before training, not concurrently, to keep VRAM.
- Budget per reference (assumed, researcher measures): **Fast** 10 min GPU /
  40 min CPU, **Best** 25 min GPU; hard cap, JSON progress, SIGTERM cancel.
- Data: clean (committable base models <= 2 MB): renders of our natives on
  our seeded drum generator; **E-GMD** (CC BY 4.0, e-kit, no stems) as hit
  material for onset and Shape priors; **Slakh2100** (CC BY 4.0) drum stems for
  separation/isolation evaluation. Conditional: StemGMD (sample rights of the
  rendering instrument undocumented) - per machine only. NC per machine for
  the owner (`ai.neural_models` §1.2): ENST-Drums, IDMT-SMT-Drums, MUSDB18 for
  evaluating separation, LarsNet weights; NC label propagates, never
  committed. Per-reference fit uses only the reference region and the owner's
  track; no reference audio is stored.

Acceptance (D0): ADR-0325/0326/0327 merged with headers (drum asset, voice
asset parse/write, plugin parameter ids/state, report keys), trainer CLI
contract (`tools/train.sh drumtone` args + progress schema), fakes (fake
trainer, fake voice asset, fake hit map) and contract tests.

## 4. DAW core  (rt-engineer)

Reuses ai.tone_match_neural N2b (session asset copy). Only addition: `.wav`
and `.voice.json` in the asset copy list. Acceptance: round-trip and missing
asset tests for the new kinds. N/A otherwise - nothing new in `Session::process()`.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

- D2a `plugins/native/tonematch_drum/`: input -> Shape -> Timbre -> + Voice ->
  trim EQ -> output/mix; mono in, stereo out; class E for the whole plugin.
  Shared loader/swap/asset resolution with the guitar plugin in a
  `tonematch_core` library; if guitar N2 is already merged, its extraction is
  a refactor PR first (refactor and feature never share a PR).
- D2b Voice player (D4 implementation, room in D2): RT onset detector (spectral
  flux on a 64-sample hop over the block, hysteresis, retrigger guard), level
  -> gain, one-shot playback; Aligned mode adds 1.5 ms lookahead **reported as
  latency** (off by default, ADR-0011 Amendment 3).
- D1a `training/drumtone/shape*`, D1b `training/drumtone/timbre*`,
  D4a `training/drumtone/voice*` (own implementation from the papers; no code
  copied from repos whose licence is unread).
- D1c isolation: `plugins/analyze/src/drum_isolate_ml*` (stem -> piece ->
  clean hits), `--isolate ml|hpss`, ADR-0066 no silent fallback.
- D1d `sonora-analyze tonematch-drum --neural`: orchestration + Verify.
Acceptance: class E (p99.9/max, quantum 128) for feather and eco with Voice on,
owner host, `ampcab-budget`-style bench; parity §7.

## 6. UI  (ui-engineer)

`ui/tone_match/**` amended per §1.3/§2 with the fake trainer from D0; Voice
section hidden when D4 is not merged. Acceptance: spec states reachable with
the fake; cancel kills the child and leaves the session unchanged.

## 7. Tests  (tester)

Labels `analyze`, `native_tonematch_drum`, `dsp_neural`; Python in
`training/tests` via `tools/train.sh test` (CPU, QUICK, < 60 s each).
- **Known truth per hit** (no ear, no hardware): seeded generator (kick: body
  sweep + click + sub; snare: body mode + ring partials + wires noise) with
  per-hit velocity and timing. Truth = generator voice T + known chain K.
  Owner side = a *different* generator voice O (body f0 offset, shorter decay)
  played with a different pattern. Reference = K(T) (S) and K(T) mixed with
  synthetic bass/guitar/cymbals/room at -6 dB (M). Evaluate on held-out hits.
- **Per-feature metrics**, each with its own assertion: attack, body f0 and
  level, sub, click/wires level + flatness, ring, T-20, spectrum, crest, H2/H3.
  Gates: S Matched with Voice; without Voice f0 must be reported as residual
  (honesty test); M Approximate; case C ESR <= 0.03; neural score >= baseline
  on every case.
- **One-factor tests**: vary only K's transient, gate, EQ band, drive, and
  only T's f0 / decay -> the right stage moves, the others stay.
- **Trigger**: onset error <= 1 ms on 95 % of clean hits at 128 blocks; zero
  triggers on cymbal-only and hi-hat-bleed fixtures at default sensitivity;
  no double trigger on flams > 15 ms apart counted as two.
- **Parity**: PyTorch vs C++ for Timbre (<= 1e-4 on 10 s) and Shape twin vs
  C++ Shape (feature distance below tolerance/4; drift fails the test).
- **Honest failure**: reverb-drenched reference -> Not reached, chain kept;
  too few clean hits -> exit 1; wrong class (snare under Kick) -> mismatch;
  corrupt/oversize/missing assets -> bypass + message; NC separator -> NC card
  and session label.
- **RT**: class E bench (`timing`, RUN_SERIAL); RTSan on the plugin; swap
  during playback, no alloc on the audio thread.

## 8. QA  (tester)

Owner host: the three cases on real files of the owner, cancel mid-fit,
offline reload, eight instances, NC label, delete an asset and reload, Voice
on a real 2-minute take. FINAL-ACCEPTANCE lines of §1.5 added by the
coordinator's chore PR (no song names).

## 9. Quality checks

rt-safety-auditor (opus) on plugin, loader and Voice player; RTSan/ASan on
`native_tonematch_drum`; class E numbers in the PR; files <= ~500 lines;
review focus: no reference audio stored, NC propagation, trigger RT safety,
latency reporting.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; ADR-0008 §1 (CUDA only in
`training/`); ADR-0066 (models, no silent fallback).

## 11. Dependencies and order

1. ai.tone_match_neural **N0** (PR #1088, ADR-0323/0324) merges first: D0
   extends its headers.
2. ai.tone_match_drums **PR-A'** (ADR-0311 contract): if not yet opened when D0
   starts, **PR-A' and D0 are one contract PR** (same `plugins/analyze`
   context, one gate; default). If already open/merged, D0 follows it.
3. ai.tone_match_drums **PR-B'** (CMA-ES drums) unchanged: baseline, seed and
   fallback; internal milestone.
4. ai.neural_models **G1 PR-B** (training pipeline, parity) before D1; **G2**
   (ORT separation) before D1c's ML path (HPSS until then, tier capped).
5. ai.tone_match_neural **N1/N2** before D1/D2 (shared trainer modules, session
   asset copy, loader); drums do not overtake guitar (owner order).
6. D3 UI after guitar N3 and D1+D2; D4 Voice last, owner veto pending.

| Slice | Agent | Diff | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| D0 contract: ADR-0325/0326/0327, headers, fakes, tests | plugin-engineer | M | high (contract) | opus | feat/tmd-neural-contract | main (+N0) | ADRs, `plugins/analyze/include`, `plugins/native/tonematch_drum/include`, `training/drumtone/schema*` |
| D1a Shape twin + fit | dsp-engineer | M | med | sonnet | feat/tmdn-train/shape | D0 + G1 PR-B | `training/drumtone/shape*` |
| D1b Timbre fit (hit-synchronous losses) | dsp-engineer | M | med | sonnet | feat/tmdn-train/timbre | D0 + N1a | `training/drumtone/timbre*` |
| D1c ML isolation + clean-hit selection | dsp-engineer | M | med | sonnet | feat/tmdn-train/isolate | D0 + G2 | `plugins/analyze/src/drum_isolate_ml*` |
| D1d analyze orchestration + Verify | plugin-engineer | M | med | sonnet | feat/tmdn-train/analyze | D0 + PR-B' | `plugins/analyze/src/tonematch_drum*` |
| D1e tests §7 (Python + analyze) | tester | M | med | sonnet | feat/tmdn-train/tests | D0 | `training/tests`, `plugins/analyze/tests` |
| D2a plugin: Shape + Timbre + loader/swap + eco | rt-engineer | L | high (RT) | opus | feat/tmdn-plugin/proc | D0 + N2 | `plugins/native/tonematch_drum/**` |
| D2b asset kinds in session copy | rt-engineer | S | high (storage) | opus | feat/tmdn-plugin/session | D0 + N2b | session asset code + tests |
| D2c RT tests, class E, goldens | tester | M | med | sonnet | feat/tmdn-plugin/tests | D0 | `plugins/native/tonematch_drum/tests` |
| D3a design | visual-designer | S | low | haiku | feat/tmdn-ui/design | main | `docs/design/tone-match*.md` |
| D3b UI window + editor | ui-engineer | L | med | sonnet | feat/tmdn-ui/window | D0 (fake) | `ui/tone_match/**` |
| D4a Voice synth fit | dsp-engineer | M | med | sonnet | feat/tmdn-voice/fit | D1 | `training/drumtone/voice*` |
| D4b Voice player + trigger (RT) | rt-engineer | M | high (RT) | opus | feat/tmdn-voice/player | D2 | `plugins/native/tonematch_drum/src/voice*` |
| D4c trigger + voice tests | tester | M | med | sonnet | feat/tmdn-voice/tests | D2 | `.../tests/test_voice*` |

PRs grouped by context (owner 2026-11-04): **5 PRs**, in this order.
1. D0 "contracts: Tone Match Drum neural assets, state and report (ADR-0325, ADR-0326, ADR-0327)" (with PR-A' when §11.2 applies).
2. D2 (a+b+c) "plugins: Tone Match Drum - Shape and Timbre in real time, session assets (ai.tone_match_drums_neural)". Integrator rt-engineer.
3. D1 (a-e) "training/analyze: Tone Match Drum neural fit - capture, isolated, mix (ai.tone_match_drums_neural)". Integrator dsp-engineer. D1 and D2 open only when CLI fit -> plugin load works end to end by hand.
4. D3 (a+b) "ui: Tone Match kick and snare neural flow (ai.tone_match_drums_neural)". Integrator ui-engineer. Replaces ai.tone_match_drums PR-C' (one UI PR for drums, not two).
5. D4 (a-c) "plugins/training: Tone Match Drum Voice blend (ai.tone_match_drums_neural)" - only after the owner's veto window; otherwise dropped.

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Owner refuses Voice (blend) | D4 dropped; f0/modes stay residual and the window says so |
| Unpaired Timbre does not beat Shape/chain | keep the best (never worse); report "Not reached by the network" |
| Shape twin drifts from C++ | Verify in C++ is the score; parity test fails the build |
| Separation leaves bleed in decay/sub | tier capped by bleed estimate; region suggestion avoids dense parts |
| No drum-piece separator with clean weights | per-machine NC (LarsNet via our ONNX export) or stem + HPSS; NC label |
| Double kick / blast beats: too few clean hits | exit 1 with "pick another region"; suggestion engine prefers sparse bars |
| Trigger misfires on bleed | sensitivity + key filter per class; default tuned on the §7 fixtures; blend default 0 % until fitted |
| Phase between Voice and close mic | blend delay and polarity fitted; Aligned mode for exact timing (latency reported) |
| Feather + Voice over class E with 8 instances | eco LSTM always produced; Voice player is a buffer read (cheap) |
| GPU missing / 4 GB VRAM full | CPU fallback, 40 min cap; separation and fit never concurrent |
| Reference is a commercial record | analysis input for personal use; only sha256 stored; no name parsed or stored |
| Toms, hats, overheads | out; later items if the owner asks |
| Protocol | none |

## 13. Done =
- [ ] D0 contract PR merged (ADR-0325, ADR-0326, ADR-0327)
- [ ] every slice merged into its feature branch by the integrator
- [ ] §7 suites pass (commands and output in each PR)
- [ ] §8 QA done; §1.5 lines in FINAL-ACCEPTANCE (owner listening, no names)
- [ ] §9 checks reported, class E numbers on the owner host
- [ ] owner's Voice veto answered or D4 dropped (recorded in the handoff)
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
