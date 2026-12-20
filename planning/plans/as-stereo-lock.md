# Plan: as-stereo-lock - AS Stereo Lock (dynamic per-band L/R balance and correlation correction)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-19
ADR reserved: ADR-0383 (coordinator confirms at launch). No BACKLOG line yet: the coordinator adds it (item id `as-stereo-lock`).
Name "AS Stereo Lock" and id `stereo_lock` are FINAL (owner, 2026-12-19). This is the complete production plugin in one PR:
DSP, descriptor, editor with meters, help, docs, tests, ADR. Nothing is cut for a "v2"; section 1 lists what is out of scope and why.

## 1. Goal and user experience  (architect)
Owner mixes metal and puts the plugin on the Main bus. His bounce: 8-12 kHz R is +2.9 dB over L, 12-16 kHz +5.8 dB, correlation 0.36 / 0.08
(references: +-0.5 dB, corr 0.45-0.56); 160-250 Hz correlation 0.16-0.44 (target 0.6-0.7). The plugin measures per band, in real time, and
corrects by itself, slowly, with no pumping: (a) L/R level imbalance, (b) low correlation by narrowing the side of that band. It only
corrects or narrows, never widens (no Haas, delay or phase tricks). Flow: insert menu -> Modulation group -> AS Stereo Lock; defaults
already do the job; the editor shows, per band, L-R balance and correlation before and after.
Out of scope (reasons): widening / raising correlation above target by adding anything (contradicts "only corrects"); linear-phase mode
(latency, mastering-only; the all-pass phase of section 5 changes no level); sidechain/external analysis (host has no
native sidechain routing for this class). Neither is a deferral: they are not part of the product.
Acceptance: on the owner's bounce, 8-16 kHz balance within +-0.7 dB and 160-250 Hz correlation raised toward the target, mono sum unchanged by the correlation stage.

## 2. Design  (visual-designer)
Faceplate "AS Stereo Lock": 4U rack panel (owner, 2026-12-19; 2U does not fit six strips), dark slate with cream legends and teal pointer knobs (own mood, no brand/logo/model number; ADR-0011).
Layout: top strip globals (BYPASS lamp, MIX, OUTPUT, SPEED group: ATTACK, RELEASE, WINDOW, THRESHOLD). Centre: six vertical band
strips side by side separated by five draggable crossover markers (drag on the frequency axis = crossover param). Each strip: BAL switch
+ MAX dB knob, CORR TARGET knob, AMOUNT knob, and a meter pair: L-R balance bar (centre zero, +-6 dB, in/out ticks) and a correlation
bar (-1..+1, target tick, in/out). Meters read the processor's telemetry (section 5), never audio from the UI thread.
Deliverables: spec in `docs/plugins/as-stereo-lock.md`, help `docs/plugins/help/stereo_lock.json` (same shape as bass_mono.json); no committed screenshots.
Acceptance: ui-engineer reviews spec; name `AS Stereo Lock` Title Case on panel.

## 3. Contracts and integrations  (architect + plugin-engineer)
No new contract: existing native `Processor`/descriptor and telemetry channel (`plugins/native/sdk`, see imager/multiband meters;
the dsp-engineer reuses that pattern exactly). One small shared-header change, no contract: `kMaxCrossoverBands` 4 -> 6 in
`common/dsp/include/sonora/dsp/crossover.h` (grep shows no other user of the constant; LrBank arrays follow it); multiband output must stay
bit-identical (its golden is the proof). No protocol, wire or session change; state persists through the plugin-state path.
Reserved: ADR-0383. Protocol none. Format none. Params append-only.
Acceptance: `tools/pre-pr.sh` no ADR clash.

## 4. DAW core  (rt-engineer)
N/A: no engine/model/session change; native plugins are hosted already.

## 5. Plugins, DSP, host  (dsp-engineer)
### Algorithm (decided)
Six bands, five crossovers (defaults 150, 400, 2000, 8000, 12000 Hz: bands 150-400 holds the owner's 160-250, 8-12 and 12+ his two HF
bands), `dsp::LrBank` (LR4, all-pass sum, zero latency, reused; bank raised to 6 bands). Stereo: two banks, L and R, same coefficients.
**Band-sum topology** (amended 2026-12-19, coordinator, after measurement; the first "delta" form `out = in + sum_b (corrected_b - x_b)`
corrected the wrong way, because a band is not in phase with the same region of the dry input: +5.8 dB read +9.15 dB out):

    out = sum_b x_b + MIX * sum_b (corrected_b - x_b)

always, in stereo: the output carries the splitter's all-pass phase constantly (no level change, no latency), neutral included; no mode
switch, no crossfade. Bit-exact only in BYPASS and in the mono layout (passthrough). Per band b with L_b, R_b:
1. Power trackers (one-pole, per sample, denormal-safe): P_L, P_R, P_LR with time constant WINDOW (default 200 ms, 50-500). Level imbalance
   d = 10*log10(P_R/P_L) dB; correlation rho = P_LR / sqrt(P_L*P_R) (below -90 dBFS on both sides: targets hold, meters publish the kNoReading sentinel, ADR-0383 Amendment 1).
2. Balance: target correction c = soft_deadband(d, THRESHOLD) / 2 clamped to +-MAX_b; gL = 10^(+c/20)... L gets -c, R gets +c when R is louder
   (opposite gains, sum of dB is zero), then renormalise so P_L'+P_R' = P_L+P_R (power preserved, so band weight in the mono image stays).
   Soft deadband: zero below THRESHOLD (default 0.5 dB), smooth-knee ramp above (no kink).
3. Correlation (feed-forward, no feedback loop, so no pumping): after step 2, M=(L+R)/2, S=(L-R)/2; for a balanced pair
   rho = (E_M - E_S)/(E_M + E_S), so the side energy that gives the target t is E_S* = E_M (1-t)/(1+t). Side gain
   k = clamp(sqrt(E_S*/E_S), 1-AMOUNT_b, 1) when rho < t, else 1. **k <= 1 always** (never widens); M is untouched, so L'+R' = L+R in this stage.
4. Ballistics: correction in dB (balance) and in k (corr) go through attack/release smoothers (ATTACK default 80 ms, RELEASE 800 ms; narrowing
   attacks, relaxing releases, slow). Gains are computed every 32 samples (exp/pow once per block) and interpolated per sample: no zipper.
5. Per-band contribution = corrected L_b/R_b minus the band input; summed into the correction. Band disabled (BAL off and AMOUNT 0) skips the band.
6. Global: out = sum of bands + MIX * correction, then OUTPUT gain (exact 1.0 when 0 dB). BYPASS short-circuits to a copy.
7. Mono layout (1 channel): passthrough untouched, like bass_mono. Sample-rate independent: time constants from ms, crossover clamped by
   `order_crossovers`, goldens at 44.1 and 48 kHz. Latency 0, declared 0 (add to the zero-latency list in
   `plugins/native/editor_tests/tests/test_default_latency.cpp`, as bass_mono). CPU class N1 target (12 band filters x 2 ch + trackers); measured by the timing helper.
8. Telemetry: per band 4 floats (balance dB in/out, correlation in/out), written by the audio thread to the SDK's lock-free telemetry
   slot, UI reads it. Output-side values come from the same trackers fed with the corrected band signals (second set of trackers, same cost).
9. RT: all state fixed-size, prepared in `prepare()`; no alloc/lock/log/throw in `process()`; denormal guard on trackers (`dsp/denormals.h`).
   Mid is never changed by the correlation stage; the balance stage changes the L+R sum only as much as the real imbalance fix requires
   (stated in the ADR and docs; owner's "mono weight" is kept by the power renormalisation).
Reuse: `common/dsp` LrBank (crossover.h), smoothing.h, denormals.h, `StereoImage` formulas as the reference for the meter maths (its 1 s/400 ms
windows are fixed, so the plugin uses its own trackers), bass_mono's passthrough/bit-exact shell and golden harness, multiband's band-meter
telemetry pattern, vocal_balance for band-dynamics ballistics layout.

### Parameters (descriptor `stereo_lock`, all automatable, ids append-only)
| id | name | range | default | scale |
|---|---|---|---|---|
| 0 kBypass | Bypass | off/on | off | toggle |
| 1 kMix | Mix | 0-100 % | 100 | linear |
| 2 kOutput | Output | -12..+12 dB | 0 | linear dB |
| 3 kThreshold | Threshold | 0-3 dB | 0.5 | linear |
| 4 kWindow | Window | 50-500 ms | 200 | log |
| 5 kAttack | Attack | 5-500 ms | 80 | log |
| 6 kRelease | Release | 50-5000 ms | 800 | log |
| 7-11 kXover1..5 | Crossover 1-5 | 40 Hz-18 kHz, ordered by `order_crossovers` | 150/400/2000/8000/12000 | log |
| 12+4b .. 15+4b, b=0..5 | Band b: Balance (on/off), Max (0-6 dB), Target (0-0.95), Amount (0-100 %) | | below |
Band defaults (Balance, Max, Target, Amount): b0 <150: off, 3, 0.80, 0 ; b1 150-400: on, 3, 0.65, 60 ; b2 400-2k: on, 3, 0.50, 0 ;
b3 2-8k: on, 3, 0.50, 30 ; b4 8-12k: on, 4, 0.50, 60 ; b5 12k+: on, 6, 0.50, 60. kParamCount = 36.
(Low band untouched by default: the low end is AS Bass Mono's job; the user may enable it.)
Deliverables: `plugins/native/stereo_lock/{CMakeLists.txt,quality.json,include/sonora/native/stereo_lock.h,src/{stereo_lock.cpp,band_tracker.{h,cpp},band_corrector.{h,cpp}},tests/}`,
registration and `ci.yml` Portable target list wherever bass_mono is (grep `bass_mono` in CMake/ci.yml/ui), crossover.h change.
Acceptance: section 7 green; every file < 500 lines.

## 6. UI  (ui-engineer)
Editor per section 2, in the faceplate framework with bass_mono's pattern (`ui/qt/src/plugin_face_racks_more.cpp`, a curve/meter item like
`bass_mono_curve*.cpp`, `ui/qt/tests/test_faceplates.cpp`, `test_plugin_groups.cpp` group "Modulation", `plugins/native/editor_tests`).
Binds to descriptor params and telemetry only; crossover markers draggable; meters smooth at UI rate. Help JSON and docs page included.
Deliverables: editor + meter item sources (split by file, < 500 lines), editor test, group entry, help json, `docs/plugins/as-stereo-lock.md`.
Acceptance: editor test renders, knobs and markers move params, meters follow a fake telemetry feed.

## 7. Tests  (tester; written with the DSP slice) `plugins/native/stereo_lock/tests/suite.cpp` -> `dsp_stereo_lock`, SONORA_DSP_QUICK=1, < 60 s (expected < 5 s)
1. Neutral and BYPASS bit-identical (all bands off / amount 0, also MIX 0, OUTPUT 0 dB); mono layout passthrough.
2. Balance: noise with R +5.8 dB in 12-16 kHz only -> after settling that band within +-0.7 dB (MAX 6); out of band untouched; MAX respected;
   P_L'+P_R' preserved within 0.1 dB.
3. Correlation: two bands with rho 0.1 vs target 0.65 -> rho in/out improves toward target, never past it; AMOUNT bounds the narrowing; M identical (mono fold L+R within 1e-6 for the corr stage alone).
4. Never widens: random and adversarial input (anti-phase, one-sided, correlated) -> |S_b'| <= |S_b| per band over all time; correlation out >= correlation in.
5. No pumping: steady noise -> gain ripple < 0.1 dB after settling; program step -> attack/release times within 20 % of the set values.
6. Already-good material (balance 0.2 dB, rho 0.6) -> output within 0.05 dB of input (deadband holds).
7. Crossover sum: engaged band at unity leaves the sum flat (+-0.05 dB) at 44.1/48/96 kHz; crossover automation sweep -> no NaN/denormal, no click > -60 dBFS.
8. Silence and denormal tails: no NaN, no drift; no reading (sentinel) below -90 dBFS.
9. Goldens `tests/golden/stereo_lock-{44100,48000}.wav`; RT no-allocation fixture (RTSan in micro build); telemetry values match direct measurement +-0.2 dB / 0.02.
10. Latency 0 declared; default-latency test lists it. Multiband golden unchanged after the 6-band constant change.
Acceptance: `ctest -R 'dsp_stereo_lock|multiband'` output and time pasted in the PR.

## 8. QA  (tester)
On the owner's session bounce (Main bus): enable defaults, check per-band balance and correlation meters against an external measure
(HF within +-0.7 dB; 160-250 Hz correlation up); A/B mono-sum level unchanged; sweep crossovers while playing (no zipper); bypass
null test; automate MIX; save/reopen restores. Report only.

## 9. Quality checks
RTSan on `dsp_stereo_lock`, rt-safety-auditor on `src/*.cpp` (opus-or-pleno min pleno), code-reviewer focus: band-sum topology, bypass bit-exactness, k <= 1 proof,
telemetry thread safety, descriptor ids, crossover.h change. Docs: ADR-0383, `docs/plugins/as-stereo-lock.md`, help json, one line in `brain/INDEX.md`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `design-faceplates.md`; CLAUDE.md RT rules.

## 11. Dependencies and order
Single feature, single PR (plugins context). Slice A0 first on the branch (tiny), then A and B in parallel, integrator merges.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A0 6-band LrBank constant + multiband golden check | dsp-engineer | S | high (shared dsp) | opus | feat/as-stereo-lock-bank | origin/main | common/dsp crossover.h, its test |
| A DSP + descriptor + tests + ADR-0383 + registration | dsp-engineer | L | high (RT path, shared header, telemetry) | opus | feat/as-stereo-lock-dsp | A0 | plugins/native/stereo_lock/**, CMake/ci.yml lists, brain/decisions/ADR-0383*, brain/INDEX.md |
| B faceplate spec, editor, meters, help, docs, editor test | visual-designer -> ui-engineer | L | med | sonnet | feat/as-stereo-lock-ui | A's header commit | docs/plugins/*, ui/qt/**, editor_tests |
| C review + QA | code-reviewer, rt-safety-auditor, tester | M | med | sonnet (reviews >= author tier rule: rt-safety-auditor opus on A) | - | feature branch | - |
Build: ONE cycle after integration, `tools/build-slot.sh tools/micro-build.sh` (never wrapped in `timeout`; exit 75 -> `tools/build-wait.sh`), then `SONORA_DSP_QUICK=1 ctest -R 'dsp_stereo_lock|multiband'`.
Lands after the open AS Bass Mono PR (same registration lists). PR title: `AS Stereo Lock: per-band L/R balance and correlation correction (ADR-0383)`

## 12. Risks and open questions
| Question | Default |
|---|---|
| Correlation estimator needs the balanced-pair assumption | Step 3 runs after balance; test 3/4 prove the bound; assumption: real material tracks it (measure on owner's bounce, QA) |
| Narrowing S changes timbre of band | accepted: only below-target bands, slow, amount-limited; AMOUNT default 30-60 % |
| Balance stage moves L+R slightly | power renormalised; documented; user can turn BAL off per band |
| 6 bands fixed, no 4-5 option | fixed 6; unwanted band = AMOUNT 0 + BAL off (skipped, no CPU) |
| CPU class N1 vs N0 | measure; if over class, eco mode per ADR-0011 s3.5 before shipping (hand to researcher: ns/sample at 48 kHz) |
| Telemetry slot size/pattern | assumption: SDK slot holds 24 floats; dsp-engineer verifies in `sdk/processor.h`, else adds append-only |
| Reference "balance" sign convention (R minus L, as StereoImage) | follow StereoImage: positive = right louder |

## 13. Done =
- [ ] A0 merged on the feature branch, multiband golden unchanged
- [ ] slices A and B merged into feat/as-stereo-lock by the integrator
- [ ] section 7 tests pass (command and output in the PR)
- [ ] QA of section 8 done
- [ ] section 9 quality checks reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
- [ ] for the owner: PR on main, nightly green, then .deb rebuilt only when every requested item is on main
