# Plan: as-bass-mono - AS Bass Mono (frequency-dependent mono for tracks and buses)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-17
ADR reserved: ADR-0382 (next free on origin/main and open PRs, checked 2026-12-17; the coordinator confirms at launch).
No BACKLOG line exists yet: the coordinator adds it in its chore PR (item id `as-bass-mono`).

## 1. Goal and user experience  (architect)
Owner mixes metal with double-tracked guitars hard L/R. He inserts **AS Bass Mono** on a track or bus,
sets "Mono below" to ~90 Hz and hears the low end fold gradually to the centre while everything above
keeps its width (100 % or what he sets). No hard cut, no latency, mono-safe.

Flow: insert menu -> Modulation/Imaging group -> AS Bass Mono -> faceplate opens -> turn FREQ,
SLOPE, WIDTH LOW, WIDTH HIGH; the curve display shows width vs frequency; every control automatable.

Out of scope (v1): a point-drawn curve (6-8 nodes), side-listen solo, correlation meter (AS Imager
and the meter bridge already show correlation), linear-phase mode, oversampling.
Acceptance: the plugin loads on mono-in/stereo-out-free stereo tracks and buses, default settings make
the side channel below ~90 Hz go to 0 and above it stay at 100 %, and nothing else changes.

## 2. Design  (visual-designer)
Faceplate "AS Bass Mono": a narrow 1U rack strip in our own style - brushed dark graphite, cream legends,
amber pointer knobs (Imager family mood), no brand, no logo, no model number (ADR-0011, design-faceplates.md).
Left to right: FREQ (large stepped-feel knob, 20-500 Hz log scale), SLOPE (4-position rotary
6/12/18/24), WIDTH LOW (small knob, 0-100 %), WIDTH HIGH (small knob, 0-200 %), BYPASS toggle with
amber lamp. Centre: a small "scope" window drawing width (%) against log frequency 20 Hz-20 kHz with the
transition region shaded; drawn from the parameter values only (no audio analysis, no RT traffic).
Deliverables / paths: spec section in `docs/plugins/as-bass-mono.md`; no committed screenshots.
Acceptance: spec reviewed by ui-engineer; names follow `AS <Name>` Title Case.

## 3. Contracts and integrations  (architect + plugin-engineer)
No new contract: the plugin uses the existing native `Processor` interface and descriptor
(`plugins/native/sdk`, `sonora/native/processor.h`), the same as AS Imager/AS Utility. No wire,
protocol or session-format change; parameters persist through the existing plugin-state path.
Hence no separate contract PR: ADR-0382 travels with the code in the single feature PR.
ADR-0382 "AS Bass Mono: complementary side-only crossover" records section 5's algorithm and the
rejected alternatives.
Reserved numbers: ADR-0382. Protocol: none. Format: none.
Plugin id `bass_mono` (never changes with the display name).
Acceptance: `tools/pre-pr.sh` reports no ADR-number clash.

## 4. DAW core  (rt-engineer)
N/A - no engine, model or session change; native plugins are already hosted.

## 5. Plugins, DSP, host  (dsp-engineer)
### Algorithm (decided)
M = (L+R)/2, S = (L-R)/2. **M is never touched.** The side signal is split by a complementary
crossover at FREQ and recombined with two gains:

    S' = wL * LP_n(S) + wH * HP_n(S)      L' = M + S',  R' = M - S'

- SLOPE 6 dB/oct: first-order complementary pair (LP = 1/(1+s/wc), HP = 1 - LP); LP+HP = 1 exactly,
  so |S'| moves monotonically from wL to wH with no ripple and no phase error when wL = wH.
- SLOPE 12 / 24 dB/oct: Linkwitz-Riley LR2 (HP polarity inverted) / LR4; LP and HP are in phase, so
  |S'| = wL|LP| + wH|HP|, monotonic, the sum an all-pass. 18 dB/oct: third-order Butterworth pair
  with HP inverted (sum all-pass, |LP|^2+|HP|^2 = 1); small (<0.5 dB) bump allowed and tested.
- Mono fold: L'+R' = 2M for every setting - bit-exact against L+R up to the M/S float round trip
  (tested at <= 1e-6 relative, and exactly equal when computed as (L+R) path - see bypass).
- Transparency: when wL == wH the crossover is skipped and S' = wH*S (no all-pass phase); when
  wL == wH == 100 % the processor copies input to output bit-exactly (short-circuit, also on BYPASS).
- Phase: only S sees the all-pass phase of the crossover, and only when wL != wH; this is the price of
  a smooth, latency-free curve and is stated in the ADR. Latency: 0 samples, declared 0.
- Parameter changes: FREQ and widths smoothed with a one-pole (~20 ms) per sample for gains, filter
  coefficients recomputed every 32 samples from the smoothed FREQ (TPT/SVF topology, stable under
  modulation). SLOPE switch crossfades 10 ms between old and new filter state (both states preallocated).
- RT: all state is fixed-size members sized in `prepare()`; no alloc/lock/log/throw in `process()`.
  Mono input: passes through untouched (S = 0).
- CPU class N0 (ADR-0011): at most 8 biquad-equivalents on one channel; expected far under the class.

### Why not a point curve (rejected for v1)
A 6-8 point curve needs either a filter bank (phase sums and ripple between bands, CPU) or an FIR
(latency). The owner's request is fully expressed by FREQ + SLOPE + two widths; a point curve can be a
v2 if he asks, behind the same descriptor (new params appended, ids unchanged).

### Parameters (descriptor `bass_mono`, all automatable)
| id | name | range | default | unit/scale |
|---|---|---|---|---|
| 0 kBypass | Bypass | off/on | off | toggle |
| 1 kFreq | Mono Below | 20-500 Hz | 90 Hz | log |
| 2 kSlope | Slope | 6/12/18/24 dB/oct | 12 | stepped (enum) |
| 3 kWidthLow | Width Low | 0-100 % | 0 % | linear |
| 4 kWidthHigh | Width High | 0-200 % | 100 % | linear |
Deliverables / paths: `plugins/native/bass_mono/{CMakeLists.txt,quality.json,include/sonora/native/bass_mono.h,src/bass_mono.cpp,src/side_crossover.{h,cpp},tests/}`,
registration where imager is registered (plugin list / `plugins/native/CMakeLists.txt`, reachable from
`sonora_portable`), `ui/qt/tests/test_plugin_groups.cpp` group "Modulation" (same as imager).
Acceptance: section 7 suite green; every source file < 500 lines.

## 6. UI  (ui-engineer)
Faceplate editor from section 2, built the way imager's editor is (`plugins/native/editor_tests` pattern,
generic native-editor framework); binds only to the five descriptor params. Curve drawn from params.
Deliverables / paths: the editor source next to the other native faceplates (follow imager's), editor test
in `plugins/native/editor_tests`.
Acceptance: editor test renders, knobs move the params, curve redraws.

## 7. Tests  (tester; written by dsp-engineer with the DSP slice)
`plugins/native/bass_mono/tests/suite.cpp` -> ctest target `dsp_bass_mono` (label of the plugins
module, in the Portable MSVC `--target` list in `.github/workflows/ci.yml`), run with `SONORA_DSP_QUICK=1`,
< 60 s Release (expected < 2 s):
1. Mono fold: random stereo noise, any setting -> L'+R' == L+R within 1e-6.
2. Transparency: wL = wH = 100 % -> output bit-identical to input; BYPASS bit-identical.
3. wL == wH (e.g. 50 %): S' = 0.5 S exactly, no phase.
4. Transition response per slope: side sine sweep, measured side gain at FREQ/4, FREQ, 4*FREQ matches
   the analytic curve +-0.5 dB; monotonic between wL and wH (18 dB bump <= 0.5 dB).
5. Defaults: side at 30 Hz < -20 dB; side at 1 kHz within 0.1 dB.
6. Automation: FREQ swept 20->500 Hz and SLOPE switched mid-block -> no NaN/denormal, no step > -60 dBFS click.
7. RT: no allocation in `process()` (existing alloc-guard fixture used by the other native suites;
   RTSan runs on it in the micro build).
8. Mid untouched: M' == M for mid-only input in any setting.
Acceptance: `ctest -R dsp_bass_mono` output pasted in the PR with the time.

## 8. QA  (tester)
On a session with double-tracked L/R guitars and bass: insert on the guitar bus; default -> mono check
(master mono) unchanged level of mid; lows centred on a goniometer below 90 Hz; sweep FREQ while playing
(no zipper); automate WIDTH HIGH; save, reopen, settings restored. Report only, no screenshots committed.

## 9. Quality checks
RTSan on `dsp_bass_mono` (micro build), rt-safety-auditor on `src/*.cpp` (pleno), code-reviewer focus:
smoothing/crossfade correctness, mono-fold claim, descriptor ids. CPU class N0 measured by the suite's
existing timing helper. Docs: `docs/plugins/as-bass-mono.md`, ADR-0382, one line in `brain/INDEX.md`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `design-faceplates.md`;
CLAUDE.md "Rules for the real-time path".

## 11. Dependencies and order
No contract PR (existing interface). Slices A and B in parallel; integrator (the dsp-engineer of A) merges B.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A DSP + descriptor + tests + ADR-0382 + registration | dsp-engineer | M | med (one plugin) | sonnet | feat/as-bass-mono-dsp | origin/main | plugins/native/bass_mono/**, plugins/native/CMakeLists.txt, ci.yml target list, brain/decisions/ADR-0382*, brain/INDEX.md |
| B faceplate spec + editor + editor test | visual-designer -> ui-engineer | M | med | sonnet | feat/as-bass-mono-ui | A's header commit | docs/plugins/as-bass-mono.md, editor files, plugins/native/editor_tests |
| C review + QA | code-reviewer, rt-safety-auditor, tester | S | med | sonnet | - | feature branch | - |
Build: ONE cycle after integration, `tools/build-slot.sh tools/micro-build.sh` (never wrapped in `timeout`;
if it exits 75, collect with `tools/build-wait.sh`), then `SONORA_DSP_QUICK=1 ctest -R 'dsp_bass_mono'`.
Integrator: dsp-engineer of slice A.  Grouping: one feature, one PR (plugins context), lands after any
open imager/utility PR to avoid conflicts in the registration list.
Single PR title: `AS Bass Mono: frequency-dependent side width (ADR-0382)`

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Point curve wanted? | No for v1 (section 5); params appended in v2 if asked |
| Width High above 100 %? | Allowed to 200 % (matches imager); default 100 % |
| All-pass phase on S audible? | Assumed inaudible on bus use; owner A/B in QA; wL==wH path has none |
| 18 dB/oct bump acceptable | <= 0.5 dB, tested; else drop 18 from the enum |
| Group in insert menu | "Modulation" like imager |

## 13. Done =
- [ ] contract PR merged - N/A, no contract change
- [ ] slices A and B merged into feat/as-bass-mono by the integrator
- [ ] section 7 tests pass (command and output in the PR)
- [ ] QA of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
- [ ] for the owner: PR merged on main, nightly green, then the .deb is rebuilt and installed only when
      every requested item is on main (owner rule); the plugin then shows in the insert menu.
