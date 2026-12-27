# Plan: native-mastering-v2 - a mastering console that follows the whole mastering flow

Status: draft   (approved only by architect sign-off, below)
Written by: dsp-engineer (phase 1: analysis and plan, asked by the coordinator)   Dispatched by: lead   Architect sign-off: pending
Every section is filled or says `N/A - <reason>`.

Revision 2, 2026-12-27. The owner rejected revision 1 (a new plugin of six
sections): "It must really be a mastering plugin based on the whole
mastering flow." This revision is one console that walks a mastering
engineer's flow stage by stage, built first from the processors we already
have, then improved stage by stage.

Study behind this plan (tools on the market, our inventory, the owner's mix
measured): `brain/research/2026-12-27-mastering-tools.md`. Read its sections
2 and 3 before a slice.

Depends on: the review of the de-esser, the compressors, the gate and the
two-rack Tube EQ (agent a44c936001e4e1b00; the coordinator fills in its plan
file name here). This plan does not redo that work: it uses those processors
as stages and takes their improved versions when they land.

Owner, 2026-12-27: a master that "actually masters"; more weight on kick and
toms "like surgery" without crushing the mix or harming other frequencies;
lows and sub-lows uniform as in his references; on a phone the hi-hat and
cymbals scream with no definition.

## 1. Goal and user experience  (architect)

One insert on the Master, **AS Mastering** (new processor
`org.sonora.mastering2`; today's console keeps its id and is shown as
"AS Mastering Console"; section 12). It is a rack of fourteen stages in the
order an engineer works. Every stage is visible, has its own bypass, its own
meter (gain change or reduction, in and out level) and every one of its
parameters on screen.

| # | Stage | What the engineer does there |
|---|---|---|
| 1 | Input check and gain staging | Is the mix clipped or already limited? Trim to a working level. |
| 2 | Analysis and reference | Listen to the song; load a reference; see where they differ. |
| 3 | Corrective EQ, mid/side | Remove what is wrong: rumble, resonances, mud; per mid and side. |
| 4 | De-ess and harshness | Hold sibilance and cymbal harshness down, only when they happen. |
| 5 | Low-end management | Even lows, mono below a crossover, weight on kick and toms. |
| 6 | Tonal EQ | Colour: the two-rack passive tube EQ. |
| 7 | Glue compression | A few dB, slow, linked. |
| 8 | Multiband dynamics | Only where a band misbehaves. |
| 9 | Saturation and colour | Density and harmonics. |
| 10 | Transient | Attack against sustain. |
| 11 | Stereo image | Width per band, correlation safe. |
| 12 | Clipper | Round the tallest peaks before the limiter. |
| 13 | True-peak limiter | Reach the level under the ceiling. |
| 14 | Output | Loudness target per destination, dither, checks (mono, phone, codec), level-matched A/B, export and the report. |

Flow:
1. Insert it last on the Master. With no profile every stage is neutral and
   the audio passes at the console's fixed latency.
2. Stage 1 speaks first. If the mix is clipped or already limited it says so
   in a held notice, with the figures, before anything else.
3. Press **Master** and play the loudest part (20 s or more), or run the
   analysis on the whole song offline. The console sets every stage and
   writes, per stage, what it set and **why**, with the measured number ("Low
   end: 85 Hz stands 4.7 dB over its neighbours; levelled by 3 dB"). A stage
   it found no reason for stays bypassed and says "nothing to do". One undo
   step.
4. Everything is editable afterwards. A stage the operator touched is marked
   "manual" and the next Master run leaves it alone unless he releases it.
5. Four macros on top, each around what Master chose: **Bass**,
   **Brightness**, **Width**, **Loudness**.
6. Stage 14: choose the destination (Streaming -14 LUFS / -1 dBTP, Loud
   -9 / -1, CD -9 / -0.3, Custom); check in Mono, Phone and Codec; A/B at
   matched loudness; Delta (only what the console changed).
7. **Export** opens the Bounce window with the destination's settings (WAV 24
   bit, WAV 16 bit with dither, MP3) and writes the **report** beside the
   file: before and after figures, each stage's settings and reasons, and the
   "fix in the mix" list.

Out of scope: per-track fixes; neural stem separation in the real-time path;
any model of, fit to, or null against another product's output (ADR-0004,
ADR-0011 section 5); a sub-harmonic generator on the master; album
sequencing, ISRC and DDP.

Acceptance: section 7, on generated signals in CI and on the owner's
premaster in a local run.

## 2. Design  (visual-designer)

A mastering desk, redrawn from scratch, no maker's name
(`.claude/rules/design-faceplates.md`), everything reachable at 1280x720.
- The flow as a horizontal strip of fourteen numbered stage tiles: name,
  bypass lamp, a small meter, "auto" or "manual", and the one-line reason.
  Selecting a tile opens that stage's panel below.
- A stage built from one of our processors shows that processor's own
  faceplate (the Tube EQ's two racks, the bus compressor), not a generic
  table.
- Always visible: the Master button and its listening state; the four
  macros; spectrum with the 60-250 Hz uniformity corridor; integrated and
  short-term loudness, true peak, total gain reduction; A/B, Delta, Check;
  the held-notice line.
Deliverables / paths: `brain/specs/faceplates/mastering2.md`; original assets
under `ui/qt/assets/faceplates/mastering2/`.
Acceptance: the spec names a control for every parameter id of section 3
(the audit's rows 6 and 14 must not repeat).

## 3. Contracts and integrations  (architect + owner engineer)

Merged first, as its own small PR, with a fake console and a contract test.

- **ADR** "AS Mastering 2: the mastering flow as one console". Number
  reserved by the coordinator (next free after ADR-0385). It records: the
  fourteen stages and their order; that a stage is one of our processors
  behind a `Stage` seam (as ADR-0046 does for four); the fixed latency; the
  profile and the reasons; the manual mark; the determinism rule; the boost
  floor; the CPU budget; the audition rule.
- **Stage seam** (`mastering2/include/sonora/mastering2/stage.h`): a stage
  owns a `Processor`, a bypass with latency compensation, meters and a
  parameter range in the console's table. A stage is replaced by a better
  processor without touching the console (constructor injection; tests use
  fakes).
- **Parameter table** (`sonora/native/mastering2.h`): ids append-only,
  grouped per stage (`s03_...`), plus `<stage>_on`, `<stage>_manual`, the
  four macros, `destination`, `target_lufs`, `ceiling_dbtp`, `dither`,
  `quality`, `ab`, `delta`, `check`. **Only `quality` needs a re-activation**
  (audit row 1): the latency is one fixed number per quality whatever is on.
- **Profile and reasons**, in the processor's learned state (the hook Tonal
  Trim uses): schema 1 JSON with the measured figures, what has no parameter
  (the low-end corridor per 1/6 octave, kick and tom fundamentals, the
  resonance map), and per stage a reason code with its numbers. Texts come
  from the code, in the UI.
- **`Transport::offline`** in `plugins/native/sdk/include/sonora/native/processor.h`
  (set by the host for a bounce): the console ignores `ab`, `delta` and
  `check` when true, so an audition is never exported. The three are not
  saved and reset when a session opens. An amendment asked of the SDK's
  owner.
- **Analysis report** schema 1 (`sonora-analyze master2`) and the
  `ChainProposal` that applies it (ADR-0309, ADR-0038): one undo step.
- **Export**: no new writer. The Bounce window already writes WAV, dithers
  and encodes MP3 (`engine/control/src/bounce_sink.cpp`,
  `common/audiofile/src/mp3_encoder.cpp`); the console hands it a destination
  preset. One stage owns loudness and dither: with the console on the Master,
  bounce normalisation is off and the bounce's dither is used, not a second
  one (ADR-0318's rule, kept).
- No engine protocol change and no session-format change expected; if the
  destination preset needs a protocol field, the coordinator reserves the
  version.

Deliverables / paths: the ADR; `stage.h`; `mastering2.h`; `profile.h` and its
JSON; a fake console of fourteen pass-through stages at the declared latency;
`tests/test_contract.cpp`.
Reserved numbers (ADR, protocol, format): ADR to reserve; protocol none
expected; format none.
Acceptance: `ctest -R native_mastering2_contract` passes; the fake reports
the declared latency at 44.1, 48, 88.2 and 96 kHz; profile and reasons
round-trip; bypassing any stage leaves the others sample-aligned.

## 4. DAW core  (rt-engineer)

- The host sets `Transport::offline` for offline and real-time bounces
  (plugin-engineer writes it in `plugins/host`).
- The Bounce window accepts a destination preset from the Master's console
  (format, bit depth, dither, lossy bit rate) and writes the report file
  beside the bounce (off the audio thread).
Deliverables / paths: `plugins/host`, `engine/control` bounce request path,
`ui/qt` Bounce window.
Acceptance: a host test shows the flag true in a bounce and false in play;
`test_bounce*` cover a preset bounce of each format; RTSan clean.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

`plugins/native/mastering2`, neutral C++17. Everything is sized in `prepare`;
every `process` path is `noexcept SONORA_RT`. All stages run on one fixed
internal hop grid (128 samples at 48 kHz, ADR-0333 section 1), so playback,
real-time bounce and offline bounce are bit-identical for any block size.

### 5.1 The stages: what exists, what is weak, what is missing

| # | Stage | Exists today | Weak | Missing, built by this plan |
|---|---|---|---|---|
| 1 | Input check, gain | Loudness and true-peak meters (`dsp/loudness.h`, `true_peak.h`); AS Utility gain | Nothing warns about the input | Detector of a clipped mix (runs of samples at one level, flat tops) and of a limited one (peak-to-loudness under 9 dB with peaks within 1 dB of full scale); trim to a working level; held notice |
| 2 | Analysis, reference | Whole-mix analysis and rules as data (`plugins/analyze`, ADR-0046, ADR-0172); reference-file loading and Match (Tonal Trim, ADR-0385) | Looks only at the long-term average, where the owner's mix already equals the reference | Time and fine-structure measures (section 7 metrics); per-stage decisions with reasons; reference compared on the same measures |
| 3 | Corrective EQ, M/S | AS EQ (matched bells, high- and low-pass); Tonal Trim Adaptive and its mid/side mode; AS Stereo Lock | AS EQ has no mid/side mode; Tonal Trim is not installed (EXPERIMENTAL) | A mid/side wrapper around AS EQ; static resonance notches chosen by the analysis (fine structure 30 Hz-12 kHz) |
| 4 | De-ess, harshness | AS De-esser (one band) | The owner could not use it; it is under review in the dependent plan. One band cannot follow cymbal resonances | The reviewed de-esser as the sibilance half; a new **resonance tamer** 2-12 kHz: per 1/6 octave, the excess over the band's own smoothed envelope, cuts only, at most 6 dB, fast attack, about 80 ms release |
| 5 | Low-end management | AS Bass Mono (side removed below a frequency); AS Multiband (downward only) | Nothing levels a band upward, nothing knows a kick hit | New **leveller** (eight third-octave dynamic bells 40-250 Hz, slow gain toward the profile's corridor, +-4 dB, held during hits); **hit weight** (band-limited spectral-flux onset detector, Bello 2005, with look-ahead; a bell at the hit's fundamental for the hit's length, up to +4 dB); **low harmonics** (2nd and 3rd of 40-100 Hz, ADAA at 4x, band-passed 80-300 Hz; Larsen and Aarts 2004); boost floor: none under 40 Hz, full at 60 Hz |
| 6 | Tonal EQ | AS Tube EQ (one passive rack) | The owner does not use it: it only makes sense as two racks, ends and mids together | The two-rack Tube EQ from the dependent plan, hosted as this stage |
| 7 | Glue compression | AS Bus Compressor (`mixbus`), AS-436 (`varimu`), AS Compressor | Level jump at default settings (audit row 15); compressors are under review | Hosted with auto make-up so the stage is level-neutral; the reviewed versions when they land |
| 8 | Multiband dynamics | AS Multiband, 3 or 4 bands, linear-phase option | Crossovers and band count need a re-activation (audit row 1); downward only | Fixed linear-phase mode inside the console (latency constant); an upward side for quiet passages |
| 9 | Saturation, colour | AS Saturator, AS Tape, AS Transformer, AS Tube | `quality` needs a re-activation | One colour stage with a choice of the four, each at a fixed oversampling |
| 10 | Transient | AS Transient (wideband) | One band: lifting attack lifts the cymbals too | Three-band attack/sustain (lows, 2-8 kHz, 8-16 kHz) around the same detector |
| 11 | Stereo image | AS Imager (three bands), AS Stereo Lock | Set by hand; no floor | Correlation floor (0.2) and never wider under the mono crossover |
| 12 | Clipper | AS Clip | No oversampling by default; set by hand | Fixed 4x ADAA inside the console; drive solved with the limiter |
| 13 | True-peak limiter | AS Limiter (look-ahead, 4x detection, 8x guard; holds a 16x reference) | One band, one release; true peak off and no look-ahead by default (audit row 11) | Always true-peak, 5 ms look-ahead; **two-band** detection (crossover 120 Hz, linked above a set amount) so the lows cannot pump the rest; program-dependent release |
| 14 | Output | Bounce: WAV, dither, MP3, normalisation; BS.1770 meters; Master Assistant targets (ADR-0318) | No level-matched A/B, no checks, no report of what was done | Destination presets; A/B (bypass delayed and trimmed to the output's loudness); Delta; Check: Mono, Phone (mono, 4th-order high-pass 400 Hz, low-pass 9 kHz), Codec (encode and decode a window through our MP3 encoder, off the audio thread, heard on the next loop); the report |

### 5.2 The Master button  (`plugins/analyze`, off every audio thread)

The console's real-time path only gathers figures into pre-sized
accumulators. The decision runs on the control thread when listening ends,
stage by stage in flow order, and writes parameters, the profile and the
reasons. The same code runs in `sonora-analyze master2 <bounce.wav>` on a
whole file. Rules are data (ADR-0172). A stage marked manual is skipped. What
the master cannot fix without harm goes to the "fix in the mix" list with the
band, the time and the amount.

### 5.3 Latency and CPU

Latency: one figure per quality, declared exactly, tested against the
measured delay at every rate; a bypassed stage keeps its delay.
CPU: ADR-0011 section 3.5 gives the whole console class D (400 us p99.9,
800 us max). Fourteen stages will not be measured until they exist; a
bypassed stage costs its delay line only. The ADR sets the console's budget
(default: class D with the stages Master typically enables; 1.5 x D, as
ADR-0318 section 9 allows a Master strip, with everything on). Over budget:
the Live quality must meet it, or the bundle stays EXPERIMENTAL.

Deliverables / paths: `plugins/native/mastering2/{include,src,tests}`,
`quality.json`; `plugins/analyze/{include,src}/master2_*`;
`plugins/native/measure/src/programme_metrics.cpp`;
`docs/plugins/help/mastering2.json`.
Acceptance: section 7.

## 6. UI  (ui-engineer)

The editor of section 2: the stage strip, each stage's panel (reusing the
hosted processor's faceplate), the Master button, the reasons, the manual
mark, the macros, the output stage, the held notice, Export into the Bounce
window, the report viewer.
Deliverables / paths: `ui/qt/src/plugin_face_mastering2*.cpp` (one file per
stage group), tests in `plugins/native/editor_tests`.
Acceptance: the editor test finds a control for every parameter id; A/B,
Delta and Check are off after a session opens; a stage edited by hand shows
"manual" and survives a Master run.

## 7. Tests  (tester)

New harness metrics (`programme_metrics`), the ones the study measured by
hand: 1/6-octave low-end spread and range; slow (3 s) and fast (20 ms)
band-envelope spreads; band crest (99.9th percentile over RMS); narrow-peak
excess 2-12 kHz; mono-sum loss; the phone simulation; the 100-250 over
40-100 Hz ratio. And `tools/master-compare.py`, which prints the study's
tables for two or three files.

CI inputs are generated (ADR-0011 section 3.1): kick hits (60 Hz), tom hits
(90, 120 Hz), a bass line moving between 41 and 98 Hz with dropouts,
band-limited noise "guitars", bursts of 6-12 kHz noise with one resonant
peak, a sibilant burst; and a clipped and a limited copy for stage 1.

Console:

| # | Criterion | Bar |
|---|---|---|
| 1 | Neutral console (no profile) | equals input delayed, under 1e-5 |
| 2 | Each stage inside the console against the standalone processor, same settings | under 1e-4 |
| 3 | Any stage bypassed | the others stay sample-aligned; latency unchanged |
| 4 | Block sizes 32 to 4096; offline against real time | bit-identical |
| 5 | Latency reported equals measured, each quality, 44.1 to 96 kHz | exact |
| 6 | `ab`, `delta`, `check` set with `Transport::offline` true | output equals the normal path |
| 7 | Master run on the synthetic programme | every enabled stage has a reason with its number; a manual stage is unchanged |
| 8 | Zipper, denormals, NaN and Inf in, golden files under GCC, Clang, MSVC | the suite's usual bars |
| 9 | CPU | inside the ADR's budget, or EXPERIMENTAL |

Stages (at matched integrated loudness unless said):

| # | Stage | Criterion | Bar |
|---|---|---|---|
| 10 | 1 | Clipped and limited inputs flagged; the clean one not | all three |
| 11 | 5 | Bass +50 %: level in the hit windows, 60-100 Hz | +2.0 dB +-0.5 |
| 12 | 5 | same run: crest of 40-100 Hz, and peak-to-loudness of the whole | each loses under 1.0 dB |
| 13 | 5 | same run: third-octave long-term change, 250 Hz-16 kHz | under 0.5 dB each |
| 14 | 5 | same run: level under 40 Hz | no increase |
| 15 | 5 | Leveller: 60-250 Hz 1/6-octave spread | reduced 40 % or more; hits over median (20 ms) reduced under 1 dB |
| 16 | 5 | Leveller gain | never over +-4 dB |
| 17 | 5 | Low harmonics: 100-250 over 40-100 Hz | rises 1.5 dB or more; aliasing under -80 dBFS |
| 18 | 4 | The synthetic 9 kHz peak (1/12 octave over its octave mean) | under 1.5 dB; long-term change elsewhere under 1.0 dB |
| 19 | 4, 10 | Band crest 5-10 kHz of the burst signal | reduced 2 dB or more, first 5 ms of each burst within 1 dB |
| 20 | 7 | Glue stage at its Master setting | level change under 0.5 LU |
| 21 | 11 | Correlation after widening | never under 0.2; mono-sum loss under 3 dB per band |
| 22 | 13 | Ceiling on the 16x reference, any setting, +12 dB hot | never exceeded |
| 23 | 13 | 4 dB of reduction on kick plus a 1 kHz tone: modulation of the tone | 6 dB less than AS Limiter at the same loudness |
| 24 | 14 | Integrated against the destination's target (offline) | +-0.3 LU |
| 25 | 14 | A/B | within 0.2 LU, sample-aligned |
| 26 | 14 | Export of each destination | format, bit depth and dither as the preset; report written |

Owner's premaster, local run (not CI, file not committed): 60-250 Hz
1/6-octave spread from 2.3 dB to 1.6 dB or less and range from 9.8 dB to
6 dB or less; hits over median in 40-100 Hz not below 8.8 dB; 9.2 kHz excess
under 1.5 dB; 5-10 kHz band crest within 1 dB of 15.3 dB; 100-250 over
40-100 Hz at +0.5 dB or more; peak-to-loudness within 1 dB of the
premaster's at the chosen target; and the owner's ear on speakers,
headphones and the phone.

Deliverables / paths: `plugins/native/mastering2/tests/test_*.cpp` (one per
stage and one per console behaviour), targets `native_mastering2_*` reachable
from `sonora_portable`, labels wired in the root `CMakeLists.txt`, under 60 s
with `SONORA_DSP_QUICK=1`.
Acceptance: `ctest -R 'native_mastering2|dsp_programme'` passes; each new
test failed once against the code without its feature.
`tools/local-ci.sh --dry-run`: not run in phase 1 (no build allowed); the
slice that adds the targets pastes it.

## 8. QA  (tester)

1. Insert, Master on the owner's premaster, read the fourteen reasons, export
   WAV 24, WAV 16 and MP3; offline and real-time bounces null.
2. The already limited bounce: stage 1 warns before anything else.
3. Bass 0 to +100 %: more weight on kick and toms; Delta has only low-end
   hits.
4. Check = Phone with stage 4 on and off: the cymbals.
5. Edit a stage by hand, run Master again: the edit stays.
6. A/B at matched loudness; save, reopen: A/B, Delta, Check are off.
7. Three-file comparison of the study's section 4 when the LANDR master is on
   disk.

## 9. Quality checks

RTSan on every `process` path; rt-safety-auditor on the console, each new
stage and the SDK flag; code-reviewer on every slice (the author never
reviews); ASan on the analysis and the report; CPU bench per stage and for
the console, with machine and settings, in the PR; no file past about 500
lines; docs: help JSON (docs, site), the ADR. The researcher clears every
target curve that ships (ADR-0011 section 4.6); the owner's reference songs
are loaded by him as files and never shipped.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; ADR-0008 (neutral modules, no
platform `#ifdef`); ADR-0011 sections 3 and 5; denormals through
`common/dsp/src/arch/`; no `-ffast-math`.

## 11. Dependencies and order

The whole chain works first, from what we have; then each stage gets better.
Backlog items, each its own PR on base `main`, each usable when it lands:

1. `native-mastering-v2.contract` - section 3.
2. `.chain` - **the full flow end to end**: fourteen stages from today's
   processors (stage 6 one rack, stage 4 today's de-esser, stage 5 Bass Mono
   only), bypass and meters per stage, input check, a first Master button
   (today's rules plus the new measures, a reason per stage), macros,
   destinations, A/B, Mono and Phone checks, Export and the report.
3. `.lowend` - stage 5: leveller, hit weight, harmonics (the owner's first
   ask).
4. `.limiter` - stages 12 and 13: oversampled clip, two-band true-peak
   limiter.
5. `.harshness` - stage 4 tamer and stage 10 in three bands (the cymbals).
6. `.stages` - stage 3 mid/side and notches, stage 8 upward side, stage 9
   colour choice, stage 11 floor, Codec check.
7. `.tube-comp` - stages 4, 6 and 7 take the reviewed de-esser, two-rack
   Tube EQ and compressors (waits on the dependent plan).
8. `.master` - the Master button's full rules and reasons on the improved
   stages; the offline `sonora-analyze master2`.

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C1 ADR, stage seam, parameter table, profile, fake console, contract test | dsp-engineer | M | med | sonnet | `feat/m2-contract` | `origin/main` | `brain/decisions/ADR-*`, `plugins/native/mastering2/` |
| C2 `Transport::offline` in the SDK and the host | plugin-engineer | S | high | opus | `feat/m2-contract-sdk` | `origin/main` | `plugins/native/sdk`, `plugins/host` |
| C3 programme metrics, `master-compare.py` | dsp-engineer | M | low | sonnet | `feat/m2-metrics` | C1 | `plugins/native/measure`, `tools/` |
| H1 console: fourteen stages hosted, bypass, alignment, meters | dsp-engineer | L | med | sonnet | `feat/m2-chain-console` | contract | `mastering2/src/console_*`, `stage_*` |
| H2 input check, destinations, A/B, Delta, Mono and Phone checks | dsp-engineer | M | med | sonnet | `feat/m2-chain-io` | contract | `mastering2/src/input_*`, `output_*` |
| H3 first Master button: listen, decide, reasons, manual mark | dsp-engineer | L | med | sonnet | `feat/m2-chain-master` | contract | `plugins/analyze/src/master2_*` |
| H4 destination preset into the bounce, report file | rt-engineer | M | high | opus | `feat/m2-chain-bounce` | contract | `engine/control`, Bounce window |
| H5 faceplate spec | visual-designer | M | low | sonnet | `feat/m2-chain-design` | contract | `brain/specs/faceplates/` |
| H6 editor: stage strip, panels, Master, output, report | ui-engineer | L | med | sonnet | `feat/m2-chain-ui` | contract | `ui/qt/src/plugin_face_mastering2*` |
| L1 leveller, boost floor | dsp-engineer | L | med | sonnet | `feat/m2-lowend-leveller` | `.chain` | `mastering2/src/lowend_*` |
| L2 onset detector, hit weight, low harmonics | dsp-engineer | L | med | sonnet | `feat/m2-lowend-hits` | `.chain` | `mastering2/src/hits_*`, `harmonics_*` |
| L3 stage 5 panel, Bass macro | ui-engineer | S | med | sonnet | `feat/m2-lowend-ui` | `.chain` | editor |
| D1 oversampled clip, two-band limiter, release | dsp-engineer | L | med | sonnet | `feat/m2-limiter` | `.lowend` | `mastering2/src/loud_*`, `common/dsp` |
| E1 resonance tamer | dsp-engineer | L | med | sonnet | `feat/m2-tamer` | `.limiter` | `mastering2/src/tamer_*` |
| E2 three-band attack/sustain, Brightness macro, panels | dsp-engineer + ui-engineer | M | med | sonnet | `feat/m2-transient` | `.limiter` | processor, editor |
| S1 mid/side EQ and notches; multiband upward side | dsp-engineer | L | med | sonnet | `feat/m2-stages-eq-mb` | `.harshness` | `mastering2/src/corrective_*`, `multiband` |
| S2 colour choice, image floor, Codec check | dsp-engineer | M | med | sonnet | `feat/m2-stages-rest` | `.harshness` | processor |
| T1 reviewed de-esser, two-rack Tube EQ, compressors as stages | dsp-engineer + ui-engineer | M | med | sonnet | `feat/m2-tube-comp` | the dependent plan merged | stage adapters, editor |
| M1 full rules and reasons, `sonora-analyze master2`, assistant, help | dsp-engineer + ui-engineer | L | med | sonnet | `feat/m2-master` | `.stages` | `plugins/analyze`, `docs/plugins/help` |

No XL slice: H1, H3 and H6 are L; if one grows, the lead splits it by stage
group. Integrator: one per item, named by the lead.
Single PR title (per item): "AS Mastering 2: <contract | full chain | low
end | limiter | harshness | stages | tube and compressors | Master button>".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Name | New plugin "AS Mastering" (`org.sonora.mastering2`); the old one is shown as "AS Mastering Console", id unchanged, sessions keep loading. |
| The owner's bounce is already limited (-0.3 dBTP, 1.4 dB of inter-sample overshoot) | Ask for the premaster: master limiter and clip off, peaks at or under -6 dBFS, 24-bit or float. Stage 1 warns on such an input. |
| Fourteen stages inside class D | Not measured. Bypassed stages cost a delay line; the ADR sets the budget (D typical, 1.5 x D all on); else Live quality or EXPERIMENTAL. |
| The dependent plan (de-esser, compressors, Tube EQ) lands late | `.chain` uses today's processors behind the stage seam; `.tube-comp` swaps them. Nothing here waits except that item. |
| Boost under 60 Hz (ADR-0356 section 9 forbids it in the Finisher) | None under 40 Hz; ramp to full at 60 Hz; cuts everywhere. |
| The low end drifts 20 dB between sections; the leveller moves +-4 dB | Keep +-4 dB; report the rest as "fix in the mix". |
| Comparing with the LANDR master | Descriptive figures of the output file only (study, section 4). No null, no gain-over-time estimate, no fitting, no training (ADR-0004, ADR-0011 section 5). |
| Target curves that ship | Our own cleared profile data; the owner's references are loaded locally as files. |
| Neural stem separation | Not in the real-time path. Classical onset keying and attack/sustain split; an offline separation-assisted analysis is a later item behind licence clearance. |
| `Transport::offline` refused by the SDK's owner | Checks move to the monitor path as their own item (rt-engineer); A/B and Delta stay, with a held notice while on. |
| Export formats beyond WAV 24/16 and MP3 | Follow-up (FLAC, AAC). |
| Dither twice (console and bounce) | The bounce's dither only; the console's `dither` parameter is the preset it hands over. |
| Listening from the middle of a song against the bounce's start | The profile fixes every target; only the first 3 s after a locate can differ. |
| Old master tools | AS Mastering Console, AS Finisher and the ADR-0318 assistant stay; the assistant offers the new console as its chain after `.master`. |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
- [ ] the owner's premaster meets the local figures of section 7, and he has heard it
