# Plan: finisher.role_rack 11h - Air, high cut, notes and band width in AS Finisher Modern

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-22
Parent: `planning/plans/finisher.role_rack.md` (section 11h points here; sections
00, 0b, 11e-11g and ADR-0356 sections 15-18 bind this plan).

Every section is filled or says `N/A - <reason>`. Owner names (tracks,
artist, song, session) stay out of the repo: roles and "the reference mix".

## 1. Goal and user experience  (architect)

The rack (only AS Track Finisher / AS Finisher Master, Modern, 5 buses, 0 AS
EQ inserts) still misses the reference mix in four measured places (fresh
renders, sign: rack stronger = negative per-band gain_db):

1. **Air.** Rack too strong above 12 kHz: 12.9 kHz -2.7 dB, 14.5 kHz -5.0 dB,
   +2..+8 dB up to 18 kHz (checked against a WAV bounce of the reference,
   not the MP3). The reference's Main chain: high shelf 14 kHz -3.3 dB Q 0.7,
   bell 10.16 kHz -4.8 dB Q 2, LPF 17.0 kHz and LPF 18.8 kHz (12 dB/oct
   each), bell 16.3 kHz -0.9 dB Q 6; per-bus LPFs on the guitars (groups at
   5.8 kHz and 8.3-8.8 kHz, the guitar bus at 9 kHz, all 48 dB/oct). The
   Modern Master has only `tilt`, saturated at -100 % with a residual.
2. **Width per band.** 150-400 Hz: correlation +0.20 and side/mid -2.24 dB
   (rack too mono); 0.4-2 kHz correlation -0.08; below 150 Hz S/M +1.74 dB
   (hard-panned guitars carry bass in the side). The reference uses
   mid/side processing and a guitar print mono below 110 Hz.
3. **Narrow notes.** 508 Hz -3.3 dB, 127 Hz -2.9 dB, +/-2 dB ripples at
   63-130 Hz and 0.7-3.2 kHz, out of reach of the broad Learn shelves.
4. Tape head bump / HF: **not needed** (measured: not the cause). No work.
5. Drum bleed gating (toms/snare) and the reference's offline bounce
   problem: **out of scope**, BACKLOG notes only (section 12).

What the operator sees: on AS Finisher Master (Modern) an **Air** row (Air,
Air freq, High cut, Slope) and a **Notes** row (four bells); on AS Track
Finisher (Modern) a **High cut** pair and a **Width** row (Mono below, Width
split, Width low, Width high). Every new control at its default does
nothing, and a Classic instance shows none of them. The rack tools set them
through the same `SetInsertParams` batch as `trim`/`tilt` today.

Out of scope: any change to Classic behaviour; automation of the new params;
tape modelling; gating; new plug-ins; EQ inserts in the rack.

Acceptance (rack gate, G4 round 4, section 8): air bands within +/-1.5 dB,
per-band width within tolerance, notes within +/-1.0 dB, Classic and
Modern-without-the-new-params bit-identical, reported latency unchanged.

## 2. Design  (visual-designer)

N/A for new artwork - the controls are knobs and choices in the existing
Finisher editor's Modern panel, laid out by the generic param rows the
editor already builds for `trim`/`tilt` (ADR-0356 section 17). The
`ui-engineer` checks the rows fit at the editor's minimum size; no
faceplate change, no screenshot committed.

## 3. Contracts and integrations  (architect + plugin-engineer)

**ADR: no new number.** This is ADR-0356 **section 19** ("Air, high cut,
notes and band width, Modern only"), the same pattern as sections 16 and
17: Finisher-local params appended to state v3. **Protocol: no bump**
(stays 128) - plugin params travel through the existing descriptor and
`SetInsertParams` wire; no header in `contracts/` changes. If the
coordinator's `pre-pr.sh` ADR check wants a fresh number for a section of
an existing ADR, it does not: sections 16-18 landed the same way.

State rules (binding, from ADR-0356 sections 11 and 17):
- ids and indices **append-only**, after the last existing param of each
  descriptor; `state_version` stays 3; every new param has `absent_value`
  equal to its default, so a v3 session saved before this loads unchanged;
- none automatable (`automatable = false`), none in the Classic editor;
- Classic ignores them all; a Classic render is bit-identical (goldens);
- each stage is **not run** when its params are at the neutral default and
  its ramp has settled, so Modern with all new params at default renders
  bit-identical to today's Modern (per role, Master and Track);
- all filters IIR, minimum phase, **latency 0**: `latency()` is unchanged
  for every role and every value; no value may change the reported latency
  (path-dependent latency is forbidden; PDC stays exact across tracks).

### 3.1 Master (AS Finisher Master, Modern) - 16 params appended after `tilt`

| id | name | unit | range | default (= absent) | neutral |
|---|---|---|---|---|---|
| `air` | Air | dB, linear, step 0.1 | -12 .. +6 | 0 | 0 |
| `air_hz` | Air freq | Hz, log | 4000 .. 16000 | 12000 | any (shelf at 0 dB) |
| `hicut_hz` | High cut | Hz, log; top value shows "Off" | 4000 .. 22000 | 22000 | 22000 = off |
| `hicut_slope` | Slope | choice 12 / 24 / 48 dB/oct | 0..2 | 1 (24) | any (cut off) |
| `note1_hz` .. `note4_hz` | Note n | Hz, log | 40 .. 16000 | 125, 500, 1000, 4000 | any |
| `note1_db` .. `note4_db` | Note n gain | dB, step 0.1 | -12 .. +6 | 0 | 0 |
| `note1_q` .. `note4_q` | Note n Q | log | 0.5 .. 12 | 2 | any |

Order of appending: `air`, `air_hz`, `hicut_hz`, `hicut_slope`, then
`note1_hz`, `note1_db`, `note1_q`, ... `note4_q`.

### 3.2 Track (AS Track Finisher, Modern) - 6 params appended after the last Track param

| id | name | unit | range | default (= absent) | neutral |
|---|---|---|---|---|---|
| `hicut_hz` | High cut | Hz, log; top shows "Off" | 4000 .. 22000 | 22000 | off |
| `hicut_slope` | Slope | choice 12 / 24 / 48 | 0..2 | 2 (48) | any |
| `mono_hz` | Mono below | Hz, log; bottom shows "Off" | 20 .. 250 | 20 | 20 = off |
| `width_hz` | Width split | Hz, log | 100 .. 2000 | 400 | any |
| `width_low` | Width low | %, linear | 0 .. 200 | 100 | 100 |
| `width_high` | Width high | %, linear | 0 .. 200 | 100 | 100 |

`width_low` is the band from `mono_hz` (or DC when off) to `width_hz`;
`width_high` is above `width_hz`. On a mono instance the width row is
inert and hidden.

Fake / contract test (PR B, section 11): the descriptors carry the params,
the stages exist as inert no-ops, tests pin ids, indices, ranges,
defaults, absent values and non-automatable; Classic and Modern-default
renders bit-identical; `latency()` equal before/after.

Deliverables / paths: `plugins/native/finisher/src/param_tables.cpp`
(append only), `brain/decisions/ADR-0356-*.md` section 19 (amendment),
`plugins/native/finisher/tests/test_modern_air_contract.cpp`.
Reserved numbers: ADR none (ADR-0356 s.19), protocol none (128), format none.
Acceptance: `ctest -L native -R native_finisher` green; the param-pin test
fails if any id, index, range or default moves.

### 3.3 What already exists (audit, main 2026-12-22)

- **Classic Master `width`** (0-100 %, default 50): an *adaptive* per-band
  side-vs-mid correction that ends in the Classic FIR (`WidthStage`,
  `src/classic/stages.cpp`), Master only, steering toward a target, frozen
  by ADR-0356 s.15/18. It is not a fixed per-band width, not on Track, and
  cannot be reused without a seam that changes nothing; it is not used.
- **Modern paths** (`path_kinds.cpp`, `path_factory_native.cpp`) already
  instantiate `org.sonora.bass_mono` and `org.sonora.stereo_lock` - but as
  **parallel** paths summed into the dry; a width or mono move must be
  **serial** on the summed signal, so a path cannot do it (the dry would
  keep the side).
- **AS Bass Mono** (ADR-0382): the side-only complementary crossover
  (`plugins/native/bass_mono/src/side_crossover.h`, private), latency 0,
  bit-exact at 100 %/100 %. This is the kernel reused here.
- **Taste layer** (C3, `taste_layer.h`, `tonal_profile.h`): 12 bell/shelf
  slots in the Track/Master tonal stage, filled from **profile data**
  (`taste[]`), flagged `generic`/`recording`. It is implemented. It cannot
  carry this mix's notes without writing recording-specific bells into the
  shipped `dense` profile (a song inherited by every user), and it has no
  per-instance params - hence the four `note*` params (section 5.3).
- **Tone** (`tone.h`): 4.5 kHz shelf + 80 Hz bell, linear in `tilt`; stays.
- **Learn** shelves: +/-6 dB broad bands; unchanged.

## 4. DAW core  (rt-engineer)

N/A - no engine, model, session format or wire change; the params ride the
existing plugin descriptor and `SetInsertParams`.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

Chain after this plan (Modern only; new stages in **bold**):

- Master: core -> tonal -> paths -> glue -> level_match -> match -> Tone ->
  **Air** -> **Notes** -> Trim -> Loudness -> guard (ceiling last).
- Track: core -> tonal -> paths -> level_match -> match -> **Width** ->
  **HighCut** -> (existing tail).

`level_match` and `match` measure before the new stages (as for Tone/Trim),
so they never give back what the operator set; the level loop is closed by
`rack-role-levels` / `rack-loud-solve` (11f) as today. With the guard off,
a boost in Air or Notes has no true-peak bound and the report says so (as
section 17).

### 5.1 Air stage (Master) - `modern/air.h`, `src/modern/air.cpp`
- High shelf at `air_hz`, Q 0.707, gain `air` dB; matched design
  (Vicanek, `dsp/biquad.h`) run as trapezoidal SVF (Simper), as `tone.h`.
- High cut: Butterworth cascade of 1/2/4 second-order SVF sections for
  12/24/48 dB/oct at `hicut_hz`, clamped to 0.45 x fs (at 44.1 kHz an
  "on" value above 19.8 kHz reads 19.8 kHz; "Off" is never clamped).
  The reference's two 12 dB/oct LPFs at 17.0 and 18.8 kHz are fitted by one
  24 dB/oct at about 17.5 kHz (the fit is unverified, section 12/R1).
- Every change ramps SVF coefficients over 20 ms (`dsp::SvfRamp`), as Tone;
  turning the cut on/off ramps from the identity design (m0=1, m1=m2=0), so
  no click and a settled neutral leaves the buffer untouched.
- Design on change only (SONORA_RT arithmetic), not per sample.

### 5.2 HighCut on Track - same `HighCut` class as 5.1 (shared header
`modern/high_cut.h`), the Master's Air stage owns one instance.

### 5.3 Notes stage (Master) - `modern/notes.h`, `src/modern/notes.cpp`
- Four peaking bells (matched, SVF), each run only when its gain is not 0
  or its ramp is running; a 0 dB bell is skipped (bit-identical).
- Gains -12..+6: deep enough for the measured -3.3/-2.9 dB and the +/-2 dB
  ripples with room, boosts capped at +6 (rail: same as `trim`).
- Minimum needed (gap 3): the taste layer's C3 plan already gives roles 12
  data-driven bells; what was missing is a **per-instance** set that the
  rack tools can fit to a residual without touching shipped profiles. Four
  bells cover 127 Hz, 508 Hz and the largest ripple in each of the two
  ripple bands; the rest must fall inside the gate or is reported. Not 12:
  every param is forever (append-only), and the fit tool shows four
  suffice (R1 checks it).

### 5.4 Width stage (Track) - `modern/band_width.h`, `src/modern/band_width.cpp`
- M/S on the stereo summed signal; the **side only** goes through two
  cascaded complementary side crossovers from AS Bass Mono (corner 1 =
  `mono_hz`, corner 2 = `width_hz`), giving three side bands scaled by 0
  (below `mono_hz`, when on), `width_low`/100 and `width_high`/100; mid
  untouched; back to L/R. Side gains ramp linearly over 20 ms.
- Exactness: at 100/100 and mono off the stage is not run (bit-identical);
  equal widths scale the side at every frequency (ADR-0382 amendment 1),
  so there is no phase step between bands.
- If `width_hz` <= `mono_hz` the low band is empty (only mono and high).
- Kernel reuse needs the side crossover public: PR A moves
  `side_crossover.h` to `plugins/native/bass_mono/include/sonora/native/`
  with no behaviour change (bass_mono goldens unchanged); the finisher
  links it (add the edge to `tools/module-deps.allow` if the DAG lacks it).

### 5.5 CPU class and eco
Worst case per stereo instance: Air 1 shelf + 4 cut sections, Notes 4
bells, Width 2 crossovers on one channel (side) = about 13 SVF sections
stereo-equivalent, against the Finisher's FIR core: expected under 3 % of
the current Modern cost. Bound, measured in `bench_finisher` (new rows
"air+notes all on", "width all on"): the Finisher's class in `quality.json`
does not change. If it does, the stage is the eco cut (Notes off in eco)
per ADR-0011 3.5; no eco is planned until the bench says so (unverified).

### 5.6 Rack tools - `tools/rack_finish_solve.py` (new module, < 500 lines)
One command `rack-finish-solve` after `rack-loud-solve`:
- **Air fit**: from `sonora-analyze compare` third-octave diffs 8-20 kHz,
  least-squares fit of (`air`, `air_hz`, `hicut_hz`, `hicut_slope`) with the
  analog model of 5.1; start at the reference Main chain values; `tilt`
  re-solved jointly (tilt range unchanged; the fit frees it from -100).
- **Guitar high cut**: `hicut_hz`/`hicut_slope` on `guitar_bus` and
  `guitar_base`/`guitar_riff` tracks, seeded at 9 kHz / 48 and 8.5 kHz / 48,
  refined on the per-role compares.
- **Width**: from per-band S/M and correlation (<150, 150-400, 0.4-2 kHz) of
  the bounce vs reference, set `mono_hz` (seed 110), `width_low` (seed 130)
  and `width_high` (seed 95) on `guitar_bus` (and `guitar_base` if the bus
  alone does not reach the gate); one-dimensional secant per band, at most
  3 render rounds.
- **Notes**: pick the 4 largest residual peaks of the smoothed (1/12 oct)
  diff 40 Hz-16 kHz, gain = -residual, Q from the -3 dB width, clamp, one
  refine round.
- Writes one `SetInsertParams` batch per insert; dry-run prints the batch;
  deterministic. Tests: `plugins/native/finisher/tests/test_rack_finish_solve.py`
  (synthetic spectra, fakes; no engine).

Deliverables / paths: as listed per stage; docs in the Finisher's
`README`/manual section for the Modern controls.
Acceptance: section 7 green; bench rows reported.

## 6. UI  (ui-engineer)

The editor's Modern panel shows the new params through the existing generic
rows (as `trim`/`tilt`); Classic panel unchanged; "Off" labels at the end
stops of `hicut_hz` and `mono_hz`; width row hidden on mono. Paths:
the Finisher editor's Modern panel source under `plugins/native/finisher/`
(or `editor_tests` if the panel is there). Acceptance: the editor test that
lists Modern rows includes the new ids; Classic row list unchanged.

## 7. Tests  (tester)

All under `plugins/native/finisher/tests/`, targets `native_finisher_*`,
labels as the existing finisher tests (reachable from `sonora_portable`).
- `test_modern_air_contract.cpp` (PR B): ids, indices, ranges, defaults,
  absent values, non-automatable pinned; v3 state saved before loads with
  defaults; Classic ignores them.
- Classic goldens unchanged: `test_classic_golden`, `test_classic_state`,
  `classic_render.txt`, WAV goldens - no golden file in the diff.
- Modern-without-role and Modern-per-role at defaults bit-identical:
  existing `test_engine`, `test_learn`, `test_path_macros`, plus a new case
  rendering every role at new-param defaults vs a golden from main.
- `test_modern_air_stage.cpp`: shelf/cut magnitude at 1/3-oct points vs the
  analog model (+/-0.1 dB below 0.4 fs); 12/24/48 slopes; 44.1k clamp; ramp
  has no step (max sample delta bound); settled neutral = untouched buffer.
- `test_modern_notes_stage.cpp`: each bell's gain at centre and -3 dB width;
  0 dB bell skipped bit-exact.
- `test_modern_band_width.cpp`: side band gains at test tones; mid
  unchanged; mono below `mono_hz` (side < -60 dB at 40 Hz with `mono_hz`
  110, 48 dB/oct crossover as the kernel's); 100/100 bit-exact; mono input
  untouched; `width_hz <= mono_hz` case.
- Latency: `latency()` for every role x {defaults, all on} equals main's.
- RT: extend `test_rt.cpp` (RTSan run on the micro build) to process with
  every new stage on and with a knob change per block; no allocation, lock
  or throw. Nonfinite input case in `test_nonfinite.cpp`.
- `bass_mono` goldens unchanged by PR A (`ctest -R native_bass_mono`).
- Python: `test_rack_finish_solve.py` (fakes).
Quick suite stays under 60 s (`SONORA_DSP_QUICK=1`), timed in the PR.

## 8. QA  (tester) - G4 round 4, the rack re-run

On the existing acceptance folder procedure (11f/11g; writes only under
`/mnt/dados/gravacoes/`, never in the repo):
1. Builder with `--mix-reference` (11g) into a new folder.
2. Learn (L1 tool step).
3. `rack-role-levels`, then `rack-loud-solve` (11e/11f).
4. `rack-finish-solve` (5.6): air, guitar high cut, width, notes.
5. `rack-role-levels` + `rack-loud-solve` once more (the new stages move level).
6. `sonora-cli mix.bounce`; `sonora-analyze compare` vs the reference WAV
   bounce, full mix and per role.
Gate (written to `planning/reviews/role-rack-acceptance.md`, new column):
- air: every 1/3-oct band 10-18 kHz within **+/-1.5 dB**;
- width: correlation per band (<150, 150-400, 0.4-2 kHz) within **+/-0.05**,
  S/M per band within **+/-1.0 dB**;
- notes: 127 Hz and 508 Hz within **+/-1.0 dB**; rms ripple of the diff in
  63-130 Hz and 0.7-3.2 kHz **<= 1.0 dB**;
- the 11e/11f gates (loudness, LRA, per-role tonal +/-0.5 dB) not worse;
- 5 buses, 0 EQ inserts (`--check`), reported latency per track equal to
  the previous run's.

## 9. Quality checks

RTSan on the micro build (RT path of the plugin); `rt-safety-auditor` on
PR C (opus, author tier); ASan/TSan nightly. Bench rows of 5.5. Files: new
stages each in their own file; `processor.cpp` and `param_tables.cpp` must
not pass ~500 lines (split the Modern param table into
`param_tables_modern.cpp` in PR B if it would). Review focus: append-only
order, neutral = not run, latency unchanged, ramp correctness.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; ADR-0356 s.15-18 (Classic frozen; seams only
behaviour-neutral - none needed here: no Classic file is touched);
ADR-0008 s.1 portability (no platform header in the stages).

## 11. Dependencies and order (delivery grouped by context)

Three PRs, all in the finisher/bass_mono context (one gate each):
- **PR A** refactor: expose `side_crossover.h` (bass_mono). Lands first or in
  parallel with B (no shared files).
- **PR B** contract: params appended + ADR-0356 s.19 + inert stages + pin and
  bit-identity tests. Small, merged before C.
- **PR C** feature: Air, HighCut, Notes, Width DSP + editor rows + tools
  solve + tests + docs. Starts from B's branch, rebases when B lands; needs A.
- Then G4 round 4 (QA, no PR; its review file goes with the next closures batch).

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A1 side crossover public | refactor-engineer | S | med | sonnet | `refactor/bass-mono-side-crossover` | main | `plugins/native/bass_mono/` |
| B1 params + ADR s.19 + inert stages + pin tests | plugin-engineer | M | high (saved-session state, Classic identity) | opus | `feat/finisher-air-width-contract` | main | `param_tables*.cpp`, ADR-0356, `test_modern_air_contract.cpp` |
| C1 Air + HighCut + Notes stages | dsp-engineer | M | high (RT path, latency/PDC) | opus | `feat/finisher-air-width/dsp-air` | B | `modern/air.*`, `high_cut.*`, `notes.*`, processor wiring, tests |
| C2 Width stage | dsp-engineer | M | high (RT path) | opus | `feat/finisher-air-width/dsp-width` | B + A | `modern/band_width.*`, tests |
| C3 editor rows | ui-engineer | S | low | haiku | `feat/finisher-air-width/ui` | B | Finisher editor Modern panel |
| C4 `rack_finish_solve.py` + test | plugin-engineer (tools) | M | med | sonnet | `feat/finisher-air-width/tools` | B | `tools/rack_finish_solve.py`, tests |
| C5 RT audit | rt-safety-auditor | S | high | opus | - | C integrated | review only |
| C6 review + tests run | code-reviewer, tester | M | med | sonnet | - | C integrated | review only |
| Q1 G4 round 4 | tester | M | med | sonnet | - | C on main | `/mnt/dados/gravacoes/` only |

Integrator: the C1 author (dsp-engineer) merges C2-C4 into
`feat/finisher-air-width`; C1 and C2 touch the processor wiring in different
functions (Master tail vs Track tail) - the integrator resolves.
PR titles:
- A: `refactor(bass_mono): expose the side crossover header (no behaviour change)`
- B: `AS Finisher Modern: air, high cut, notes and width params (contract, inert; ADR-0356 s.19)`
- C: `AS Finisher Modern: air, high cut, notes and band width stages + rack-finish-solve (finisher.role_rack 11h)`

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| New ADR number or ADR-0356 section? | ADR-0356 s.19, no new number; protocol stays 128 |
| Air on Track too (not only Master)? | No; Track gets only the high cut. Air shelf on Master suffices for the measured gap |
| Width on the Master too? | No; the gap is the guitar bed. Revisit only if G4 round 4 misses after the guitar bus |
| How many notes? | 4 on the Master; more only if R1 shows 4 miss the gate |
| Notes as params vs taste-layer data | Params (per instance, fit by tools); the taste layer stays role knowledge |
| 48 dB/oct allowed on Master too? | Yes, same class; default 24 |
| Width ramps and transients: audible? | 20 ms linear side-gain ramp; params not automatable, so only on edit |
| Pan copy (11g) may already close part of the width gap | Run 11g first in G4; the solver fits the residual only |
| CPU class changes | Not expected; if bench says so, Notes off in eco (ADR-0011 3.5) |
| Drum bleed gating for toms/snare | Out of scope; BACKLOG note for the coordinator: "finisher roles toms/snare: bleed gate (Modern path or AS Gate in the rack?) - measure first" |
| Reference session's offline `bounce.mix` problem | Out of scope; BACKLOG note: "bounce.mix offline fails on the reference session: reproduce on a synthetic session, route to engine" |
| Tape head bump / HF | Not needed (measured); no work |

Unverified (to the researcher, measurements named):
- **R1 Air model fit**: evaluate the reference Main chain's analog magnitude
  (shelf 14k -3.3 Q0.7, bell 10.16k -4.8 Q2, LPF 17.0k and 18.8k 12 dB/oct,
  bell 16.3k -0.9 Q6) plus the guitar per-bus LPFs weighted by the guitar
  share per band, and fit the 4-param Air (+ `tilt` + 4 notes); report the
  max error 8-18 kHz. If > 1.0 dB, the 10.16 kHz bell goes to a note and the
  plan holds; if still > 1.5 dB, back to the architect.
- **R2 Width**: on the guitar stems, measure S/M and correlation per band
  after `mono_hz` 110 / `width_low` 130 with the 11g pans; confirms the
  three-band split reaches +/-0.05 correlation without touching 0.4-2 kHz.
- **R3 CPU**: `bench_finisher` rows of 5.5 on the build host.
- Latency 0 is a property of IIR stages and is tested, not assumed.

## 13. Done =
- [ ] PR A merged (bass_mono goldens unchanged)
- [ ] PR B merged (pin + bit-identity tests green; ADR-0356 s.19)
- [ ] PR C merged: sub-branches integrated, section 7 green (commands and output in the PR)
- [ ] G4 round 4 gate of section 8 recorded in `planning/reviews/role-rack-acceptance.md`
- [ ] quality checks of section 9 reported (RTSan, bench, latency)
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
