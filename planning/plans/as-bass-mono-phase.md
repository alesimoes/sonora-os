# Plan: as-bass-mono-phase - AS Bass Mono: a phase-true slope, so a hard-panned guitar stops leaking above the corner

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-23
ADR: no new number. Amendment 3 to ADR-0382 (text in section 3), landed with the code.
No BACKLOG line yet: the coordinator adds it (item id `as-bass-mono-phase`). Delivery: ONE PR, one context (plugins/native/bass_mono + its editor).

## 1. Goal and user experience  (architect)
Problem (owner's coordinator, bench harness around `side_crossover.cpp`, fc 110 Hz, width low 15 %, high 100 %,
slope 12): the side S' = wL LP(S) + wH HP(S) keeps its magnitude but its phase leads M by 56 deg at 4 fc
(61 at 400 Hz, 31 at 800, 17 at 1.5 kHz, 8 at 3 kHz). For a hard-left guitar (M = S) the right channel
R' = M - S' then carries -6/-11/-17/-23 dB of it at 400/800/1500/3000 Hz. The guitars' mids change.

Finding that shapes the plan (measured below, analytic legs, python; the digital pair is the same curves
prewarped): the owner's target "S' has no phase rotation above 4 fc" and the product's "fold the side below
FREQ at 12/18/24 dB/oct" cannot both hold for ANY causal zero-latency S' = wL L + wH H. Reason: a steep
fold needs H to have a zero of order m >= 2 at DC; then H - 1 ~ -(sum of the poles)/s at high frequency, a
phase lead of about 1/x rad that no causal all-pass or shelf removes (an all-pass or HP only ever adds lead;
the shelf-zero cure leaves 15 deg at 4 fc and dips 7-17 dB between the widths, see C2). The only way out
of the fold/phase trade is latency or a mid all-pass, both ruled out by the brief (section 12).

So the plan does not change the existing slopes (old sessions must sound the same) and adds one slope that
gives up the fold steepness for phase truth:
- New slope choice 4, label "Clean" ("12 dB/oct clean" in the help). Legs: low = two cascaded one-poles at
  FREQ (the LR2 low-pass, -6 dB at FREQ), high = S - low. S' = wH S + (wL - wH) LP2(S). The legs sum to
  exactly 1 (no all-pass), so there is no all-pass phase and no "dry + all-pass" cancellation (amendment 1).
- Cost, stated on the faceplate help: the fold is 6 dB/oct below FREQ (wl = 0: -4.3 dB at FREQ/3, -1.7 at
  FREQ/2, 0 dB at FREQ, +1.25 dB peak at 1.4 FREQ), not -20 dB at FREQ/3. Users who need a deep fold keep 12/18/24.
- Slopes 0..3 and the default stay bit-for-bit as they are. Old sessions sound the same.
Out of scope: the Finisher's own use of the LR4 kernel (it has the same lead; filed as a follow-up for
finisher.role_rack, not touched here), a mid all-pass mode, latency, new parameters.
Acceptance: slope 4 at fc 110, wL 15 %, wH 100 %: hard-left leak at 400/800/1500/3000 Hz <= -29/-41/-52/-64 dB
(analytic -30/-42/-53/-65), phase of S' vs M <= 2 deg at 4 fc and 10 fc, no notch, mono sum identity, latency 0.

## 2. Design  (visual-designer)
N/A - no new control. The Slope rotary gets a fifth position and the curve display draws its law (section 6).

## 3. Contracts and integrations  (architect + dsp-engineer)
Option table (analytic, phase of S' vs M for wL 15 %, wH 100 %; leak = hard-panned R' level; fold = |S'| for
wL 0). "current" is what ships.
| Form | ph 4fc / 10fc | leak 400/800/1.5k/3k (fc 110) | fold wL=0 at fc/3 | worst dip / bump | verdict |
|---|---|---|---|---|---|
| current 6 (first-order) | +11.9 / +4.9 | -19/-25/-30/-36 | -10.0 dB | 0 / 0 | unchanged |
| current 12 (LR2 + all-pass both legs) | +56.2 / +22.9 | -6/-11/-17/-23 | -20.0 | 0 / 0 | unchanged |
| current 18 (Butterworth 3) | +29.1 / +11.5 | - | -28.6 | 0 / 0 | unchanged |
| current 24 (LR4) | +41.3 / +16.3 | - | -38.3 | 0 / 0 | unchanged |
| (a) S' = wH S + (wL-wH) LP2 with LP2 = (1+s)^-2 | +1.3 / +0.1 | -30/-42/-53/-65 | -4.3 | 0 / +1.25 dB at 1.4 fc | CHOSEN as slope 4 |
| (a) with LP3 / LP4 cascades | -0.5..-1 / 0 | -42/-59/-76 (n3), -41/-63/-84 (n4, p 1.5) | -1.2 / -1.8 | 0 / +2.2 / +2.8 dB | rejected: bump, no fold |
| (a) with LP2 poles at 2 fc (to deepen the fold) | +7.0 / +0.7 | -20/-30/-41/-53 | -9.8 | 0 / +1.25 | rejected: over the 2 deg budget |
| (a) with the Butterworth/LR4 low-pass as is | -0.8 / -0.1 | - | - | 0 / +4.0 / +4.3 dB | rejected: 4 dB bump |
| C2: S' = wL + (wH-wL) HP (no all-pass), LR2 / BW2 / LR4 | +23.7 / +9.7 (LR2), +17.6 (BW2), +35.4 (LR4) | worse than (a) | -20 / -19 / -38 | dip -7.6 / -10.1 / -17.7 dB | rejected: leaves 18-35 deg and dips |
| (a2) dry side delayed / all-passed to match the legs | = current | = current | = current | 0 | rejected: it IS the current form (the dry term cancels at fc, amendment 1) |
| (b) all-pass the mid so M and S share one phase | 0 / 0 for wH 100 % | -inf | = current | 0 | rejected: L'+R' = AP(L+R) breaks the sum identity, and the 100/100 bit-exact copy would become a phase step |
| (c) keep, add a warning | - | - | - | - | adopted only as help text for slopes 1-3 |
Slope 0 already is form (a) (high = x - low), so it is unchanged and cannot meet 2 deg (first order: 1/x).
Decision rests on the gain/phase trade above, measured; two numbers the dsp-engineer re-measures on the
digital kernel at 44.1/48/96 kHz (section 7) because the table is analytic.

ADR-0382 Amendment 3 text (to append, dated at landing):
> ### Amendment 3: a phase-true slope
> The crossover legs of slopes 6-24 sum to an all-pass, so the side S' leads the untouched mid by 56 deg
> at 4 FREQ (12 dB/oct, wL 15 %) and a hard-panned source leaks into the other channel at -6 dB at 400 Hz
> (FREQ 110 Hz), -17 dB at 1.5 kHz. Magnitude is flat; the phase is not, and the ear hears the mids move.
> No causal zero-latency S' = wL L + wH H with a fold steeper than 6 dB/oct keeps the high band in phase
> with the mid: a zero of order m >= 2 at DC leaves H - 1 ~ 1/s at high frequency (a lead of ~1/x rad) which
> only extra lead, never lag, can follow. A mid all-pass (L'+R' = L+R lost) and a linear-phase split
> (latency) were rejected. Decision: slope choice 4, "Clean": low = (one-pole at FREQ)^2, high = S - low,
> S' = wH S + (wL - wH) low. Legs sum to exactly 1: no all-pass, no cancellation, S' in phase with M within
> 1.3 deg at 4 FREQ and 0.1 deg at 10 FREQ for every width pair; the magnitude lies between the widths
> except a peak of at most 1.25 dB x (1 - wL/wH) near 1.4 FREQ. The fold is 6 dB/oct below FREQ, so the
> default-style attenuation of slopes 12-24 (-20 dB at FREQ/3) is not offered here. Parameter ids, the
> range's lower bound and slopes 0-3 are unchanged; the `slope` range grows to 0..4 and the default stays 1,
> so saved sessions load and sound as before. L'+R' = L+R, latency 0, 100 %/100 % bit-exact copy hold.
> The Finisher's LR4 use of the kernel keeps the all-pass lead; its fix is a separate item.

Contracts: `SideCrossover` public API unchanged (the Finisher compiles against it); `kSlopeCount` 4 -> 5,
`slope` max 3 -> 4, new `kSlopeClean = 4`, appended label; no wire/protocol change. Reserved numbers: none.
Acceptance: header and descriptor diff reviewed; `test_side_crossover_api` (unity-sum legs) passes for slope 4.

## 4. DAW core  (rt-engineer)
N/A - plugin only. Session load of slope 4 goes through the existing param path (a Choice value 4 in a
build that only knows 0..3 clamps to 3; documented, no forward-compat work).

## 5. Plugins, DSP, host  (dsp-engineer)
- `plugins/native/bass_mono/src/side_crossover.cpp` (+ header comment): `case 4`: `a1 = pole_[0].lp(g, x);
  a2 = pole_[1].lp(g, a1); low = a2; high = x - a2;` (same big_g_ as slope 1's a2; no `set_freq` branch,
  the `slope_ < 2` early return stays correct because case 4 needs no SVF design, make it `slope_ < 2 || slope_ == 4`).
  Smaller than LR2 (2 poles, not 4): CPU class N0 holds.
- `bass_mono.cpp` / `bass_mono.h`: `kSlopeClean`, label "Clean", `slope` max 4, `kSlopeCount` 5. The slope-switch
  warm-up/fade (amendment 2) already handles any pair; no change, the tests cover 4<->0..3.
- `shaped()` unchanged: wl*lo + wh*hi with hi = x - lo gives the (a) form exactly.
- Help text (docs/plugins/help/bass_mono.json and site/assets/help/bass_mono.json): one sentence per
  slope on phase vs fold ("12-24: deep fold, the side turns up to 56 deg against the mid above the corner;
  Clean: gentle fold, mids stay in phase").
Acceptance: `tools/build-slot.sh` micro build of `dsp_bass_mono`, `native_bass_mono` green; RTSan clean.

## 6. UI  (ui-engineer)
`ui/qt/src/bass_mono_curve.{h,cpp}`: the width-vs-frequency law for slope 4: |wH + (wL - wH) / (1 + jx)^2|
(drawn from params only). The Slope rotary gets the fifth detent (editor reads `kSlopeCount`; check the
faceplate in `plugin_face_racks_more.cpp`). Test in `ui/qt/tests/test_bass_mono_curve.cpp`: the curve for
slope 4 equals the formula at 10 points, monotone between the widths within the 1.25 dB peak.
Acceptance: `ui_bass_mono_curve`, `ui_faceplates`, `ui_plugin_groups` pass in the micro build.

## 7. Tests  (tester; written first for the RT-path rule)
In `plugins/native/bass_mono/tests/test_bass_mono_phase.cpp` (new file, label `dsp_`/`native_` as the target):
1. `test_clean_phase_4fc_10fc`: sine at 4 FREQ and 10 FREQ, FREQ in {46, 110, 250}, widths (0,100), (15,100),
   (50,100), (15,200), sample rates 44.1/48/96 kHz: |arg(S'/S)| <= 2 deg at 4 FREQ, <= 0.5 deg at 10 FREQ
   (bench numbers: 1.5 and 0.1 at wL 0).
2. `test_clean_hard_panned_leak`: L only, FREQ 110, wL 15: R level <= -29/-41/-52/-64 dB at 400/800/1500/3000 Hz.
3. `test_clean_no_notch_all_widths`: wL in {0, 5, 15, 50, 90, 99.9}, wH in {100, 150, 200} and wL=100, wH=200,
   frequency sweep 0.05..20 FREQ: |S'| >= min(wL,wH) - 0.3 dB and <= max + 1.25 dB x (1 - wL/wH) + 0.3 dB.
   Plus the same assertion for slopes 0-3 against the current envelope (pins that they did not change).
4. `test_clean_mono_sum_identity`: random stereo, every slope, widths: |(L'+R') - (L+R)| <= 1e-6; bit-exact
   copy at 100 %/100 % and bypass for slope 4; reported latency 0, measured by cross-correlation 0.
5. `test_old_sessions_unchanged`: for slopes 0-3 at FREQ 46 and 110, wL 15, a 2 s noise burst processed by
   the new build equals the committed golden (existing `golden/bass_mono-{44100,48000,96000}.wav` stay
   byte-identical: the proof of compatibility; widths 25/130 there) and a new golden for slope 4.
6. `test_slope_switch_to_clean`: the existing leak/step tests (amendment 2) extended to every pair with slope 4.
7. `test_clean_params_roundtrip`: descriptor `slope` max 4, default 1; set 4, save, load, same; load 5 clamps to 4.
8. API: `test_side_crossover_api` loops slopes 0..4 (legs sum to unity magnitude; slope 4 sums to 1).
Existing: `dsp_bass_mono`, `native_bass_mono`, `ui_bass_mono_curve` stay green; `tools/local-ci.sh --dry-run`
output pasted in the PR. Time: new suite < 5 s (SONORA_DSP_QUICK=1). Must be reachable from `sonora_portable`.

## 8. QA  (tester)
Load a saved session with AS Bass Mono at slope 12, fc 110 and 46, wL 15: renders identically (null test
against the pre-change bounce, < -120 dBFS). Then switch to Clean: guitars pair hard L/R, A/B the mids
(no image shift), the low end folds more gently. Switch slope under playback: no click.

## 9. Quality checks
RTSan on `dsp_bass_mono` (no alloc: fixed members); no new RT path code beyond a 4-line case. rt-safety-auditor
reviews the diff (pleno). File size: `side_crossover.cpp` 67 -> ~75 lines; `bass_mono.cpp` ~215; new test file < 300.
Code review focus: slope 4 must not change slopes 0-3 output by a single sample; Finisher untouched.
Docs: ADR-0382 Amendment 3, help JSON (x2), `docs/plugins/as-bass-mono.md` slope table.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`; RT rules in CLAUDE.md.

## 11. Dependencies and order
No contract PR needed (header-only enum and descriptor range, merged in the same PR: the plan changes one plugin).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 kernel case 4, descriptor, ADR amendment, help | dsp-engineer | S | med | sonnet | feat/as-bass-mono-phase-dsp | origin/main | side_crossover.cpp/.h comment, bass_mono.{h,cpp}, ADR-0382, help json x2 |
| S2 tests 1-8 | tester | M | med | sonnet | feat/as-bass-mono-phase-tests | origin/main (writes tests first, they fail until S1) | tests/test_bass_mono_phase.cpp, test_side_crossover_api.cpp, golden |
| S3 curve + rotary | ui-engineer | S | low | sonnet | feat/as-bass-mono-phase-ui | S1 | bass_mono_curve.*, plugin_face_racks_more.cpp, ui test |
Integrator: lead names one; merges S1-S3 into feat/as-bass-mono-phase.
Single PR title: "AS Bass Mono: Clean slope, side in phase with the mid (as-bass-mono-phase)".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Is a gentle (6 dB/oct) fold acceptable for the guitar use? | Yes as an extra slope; folds below ~FREQ/2 stay partial (-1.7 dB at FREQ/2). The owner lowers/raises FREQ and A/Bs; slopes 1-3 remain for deep folds. |
| New instances default to Clean? | No: default stays 12 dB/oct (the product promise, `test_defaults`). Owner may flip it after listening; a default change touches new instances only, never saved sessions. |
| Param/version bump for old sessions? | None: ids unchanged, range grows by an appended choice, slopes 0-3 bit-identical (test 5). Not "deliberately better" by itself: better only when the user selects Clean. |
| Latency or linear-phase split to get deep fold AND phase truth? | Rejected (brief: latency 0; ADR-0382 section 5). Revisit only as an offline/bounce mode. |
| Mid all-pass (b)? | Rejected: breaks L'+R' = L+R and the 100/100 bit-exact path. |
| Needs the researcher? | Yes, one measurement: the digital kernel's phase at 44.1/96 kHz for FREQ up to 500 Hz (table is analytic; bilinear warp near Nyquist is the assumption). Test 1 is that measurement. |
| Finisher LR4 has the same lead | Follow-up line for finisher.role_rack (use slope 4 or a Clean-style split per band); not here. |

## 13. Done =
- [ ] slices merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR); goldens of slopes 0-3 byte-identical
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
