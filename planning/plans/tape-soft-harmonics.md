# Plan: tape-soft-harmonics - AS Tape: soft even+odd harmonics and an open top end

Status: approved   (default for every open question in section 12)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-12
Owner report 2026-12-12: "the tape plugin is very bad: it adds a clipped distortion instead of nice soft harmonics, a more open sound."
ADR proposed: 0369 (next free on main; the coordinator reserves). The ADR travels with the code.

## 1. Goal and user experience  (architect)
A new AS Tape instance at its defaults sounds like tape saturation: at -12 dBFS (default drive 6 dB) H2 and H3 each sit about -30 to -40 dB under the fundamental and fall smoothly with order (H4 ~ H2 - 12 dB, H5 ~ H3 - 10 dB); no flat tops, no crossover step, peaks never above 0 dBFS at drive 12 with output 0 dB; the top end stays clear (no alias haze at 5, 8 and 19 kHz). Pushed hard it compresses softly, it does not clip.
Flow: owner opens a new AS Tape, plays a track, turns Drive; listens to the before/after renders (section 8) and the tuning knobs (section 12) are retuned until the owner's ear accepts. Old sessions: see section 3.
Out of scope: faceplate redesign (name stays AS Tape), head-bump/wow/flutter/EQ models, other plugins, the 512-substep solver (not the cause).
Acceptance: section 7 commands pass; owner listens to the renders and signs the timbre off (the numbers below are a starting target, not the final word: the final timbre needs the owner's ear).

Diagnosis (verified refs on origin/main): `common/dsp/include/sonora/dsp/tape.h` `JilesAthertonParams` (ms 1, a 1, k 0.45, c 0.8, alpha 0.2), no bias term anywhere in `tape_solve.h` or `common/dsp/src/tape.cpp`, so the loop is odd-symmetric and H2/H4/H6 are the numerical floor; `plugins/native/tape/include/sonora/native/tape.h`: `kFieldScale = 2.0`, `kFactors[] = {2,4,8,1}`; `plugins/native/tape/src/tape.cpp:35` quality param default 3.0 (off, no oversampling); `tape.cpp:161` drive*kFieldScale; `tape.cpp:109` norm = small-signal unity; `tape_eq_tau` NAB 50 us with `kTapePreemphasisLimitHz` 24 kHz. Only the tape plugin, `tape_response.cpp`, `test_tape.cpp` and the suite include `dsp/tape.h`, so the shared-header change touches only tape.

## 2. Design  (visual-designer)
N/A - no new faceplate; name stays "AS Tape". One new choice control "Voicing" (Classic / Open) in the existing control row if section 3 option A holds; the ui-engineer adds it with the existing Choice widget, no new art.

## 3. Contracts and integrations  (architect + owner engineer)
Ids, URIs, UIDs (SNtp / SMtp), param ids 0..9 and their order unchanged. Contract decisions:
- New param `voicing` appended as `kVoicing` after `kQuality` (id 10, Choice, 0 Classic, 1 Open, not automatable, flagged like quality). Classic = today's DSP bit for bit (old goldens stay as `tape-classic-*.wav`); Open = new DSP.
- Default for old sessions: they keep the old sound (a saved state lacking `voicing` loads Classic; a new instance opens Open). Reason: a take already mixed must not change on load. If the state loader cannot give a missing param a different default from the new-instance default (UNVERIFIED: check `plugins/native/sdk` state restore first, the grep for a version mechanism found none), fallback is: all sessions move to Open and the ADR says so (owner's complaint is that the old sound is wrong, so the cost of the fallback is small). The plugin-engineer decides by that one check and records it in the ADR.
- Default quality for new instances: 0 (eco, 2x), not 3 (off). Old sessions store their quality explicitly and keep it (assumption: the host saves every param value; verify in the same check). The editor and the response model (`tape_response`) follow Voicing.
- ADR-0369: records the bias method, the retune, the voicing flag, the default-quality change, the bars. Fake/contract test: `native_tape` loads a state without voicing and checks Classic output equals the old golden.
Reserved numbers: ADR 0369 (proposal), no protocol/format change (plugin state only).

## 4. DAW core  (rt-engineer)
N/A - no engine, model or session change; PDC picks up the new reported latency through the existing `set_latency` path.

## 5. Plugins, DSP, host  (dsp-engineer)
Open voicing, all in `common/dsp` (`tape.h`, `tape_solve.h`, `tape.cpp`) and `plugins/native/tape/src/tape.cpp`; every struct gains defaults equal to today's so Classic is unchanged.
1. Asymmetry (even harmonics). A constant field offset `d` (units of a) added to the field before the hysteresis, `H = scale*x + d`, the model's static output at rest `M0` (computed once at prepare, from the anhysteretic at `d`) subtracted, then a 1-pole DC blocker (3 Hz, double, per channel, state only: no alloc, no lock; coefficient set at prepare) after the de-emphasis. Why a field offset: it is what record bias asymmetry physically does and it gives H2 ~ A^2 and H3 ~ A^3 with H2/H3 ~ 6d/A for a tanh-like curve, so the ratio is set by one number and H2 falls smoothly with order. The blocker removes the level-dependent DC (rectification) the offset creates; at 3 Hz it costs under 2 degrees at 100 Hz. Rejected: an explicit x^2 term after the loop (gives H2 at full strength at any level, no tie to the loop, and the polynomial is itself a harmonic ladder that does not roll off with the knee). Start d = 0.12 (knob).
2. Loop retune. k 0.45 -> 0.18 a and c 0.80 -> 0.90 (still under `kMaxReversibility`), alpha 0.2 -> 0.10: narrower loop removes the zero-crossing kink (the 0.9 jump in 1/32 cycle at 100 Hz). `kFieldScale` becomes a per-voicing value 2.0 -> 0.8 so at drive 6 dB, -12 dBFS lies about 1.5 to 3 % THD (knee about -6 dBFS at drive 6); at drive 12 the knee is at about -12 dBFS, drive 24 saturates by design (drive is a record-level control, "-18 dBFS well under the knee" is held at drive <= 6; stated in the ADR). Output ceiling: a smooth limiter `y = c*tanh(y/c)` with c = 0.95 applied after the de-emphasis and LP, before the output gain, so the peak at drive 12, 0 dBFS, output 0 dB is below 0 dBFS (a tanh's knee is soft, not a clip: its own harmonics are odd and low at the ceiling). Small-signal unity gain kept (`norm_`).
3. Oversampling. New default quality eco (2x), which holds class B (`quality.json` cpu.held eco). Aliasing measured now: 5 kHz -6 dBFS drive 12 off -27.6 dB; eco audit -61.3 dBc (existing audit row). The lower field scale and softer knee reduce it further in Open; bars in section 7. UNVERIFIED: eco at 19 kHz (H2 at 38 kHz is real, 3rd harmonic 57 kHz folds at 2x; the half-band's rejection decides). The researcher measures eco/standard 5/8/19 kHz on the Open prototype before the bars are frozen; if eco misses -45 dBc at 19 kHz the default becomes standard (4x), reported over class as ADR-0011 3.5 allows beside an eco that meets it, and the ADR says so. Latency: default now reports the 2x oversampler latency (instead of 0); `set_latency` already does it; only tests that assume default latency 0 change.
4. Pre-emphasis. In Open the pre-emphasis time constant is scaled by 0.5 (NAB 50 us -> 25 us, about 10 dB boost at 20 kHz instead of about 16) with the exact inverse de-emphasis, so the small-signal response stays flat and the highs load the loop 6 dB less; scale is a new argument with default 1.0 (Classic). Knob. No extra EQ shelf (a flat chain stays measurable); "air" shelf is a follow-up only if the owner asks.
5. `tape_response.cpp` (editor curve and H2..H8 plot) follows the Open model so the display shows H2.

## 6. UI  (ui-engineer)
Voicing choice control bound to `kVoicing`; harmonics plot already shows 2..8. Deliverables: `plugins/native/tape` param table entry and `docs/plugins/help/tape.json`, `site/data/help/tape.json`, `site/data/help-pt/tape.json` text (one sentence on Voicing). Acceptance: UI micro build of the plugin editor shows the control; screenshots are not committed.

## 7. Tests  (tester)
Labels: `native_tape` (slow, as today), `test_dsp_tape`; both remain `dsp_*`/`native_*` reachable from `sonora_portable` (no new target; new cases go in the existing suites; a new file only where a suite passes 500 lines, e.g. `tests/open_voicing.cpp` added to `sonora_native_tape_suite`).
- `quality.json` (bars from the first measured Open run, numbers below are targets): `thd.open_h2_dbc` and `open_h3_dbc` at 1 kHz -12 dBFS drive 6: both in [-40, -30]; `h2_to_h3_db` band [-8, +6]; H4 <= H2 -8 dB; Classic keeps today's `thd` and `h2_below_h3_db` (-90) under a `classic` key; `thd.nominal_pct` for Open measured then set +-5 % (current 0.671 is Classic). Flat-top check: fraction of samples within 3 % of the peak at 0 dBFS drive 12 < 8 % (today 32 %). Crossover check: at 100 Hz drive 12 0 dBFS, max |y[n]-y[n-1]| over the zero-crossing region <= 0.15 (today 0.9 in 1/32 cycle). Peak: `hot.max_abs` -> max_abs <= 1.0 (0 dBFS) at drive 12 output 0, plus sine and noise 0 dBFS. DC: |mean| < 1e-4 FS after 1 s at 0 dBFS drive 12.
- Aliasing, default quality (eco), 5 kHz and 8 kHz -6 dBFS drive 0 and 12: <= -60 dBc; 19 kHz: <= -45 dBc (to be set from the measurement); standard 19 kHz <= -60, high <= -75; the existing `valve_harness.default_mode.cases` rows (`known_failing PR-2`) are updated: default_mode now eco, bars -75/-90 stay as those plan targets only if met, otherwise the researcher's measured value, never loosened silently (`gates-and-checks.md`: the change and reason go in the PR).
- Goldens `tape-44100/48000/96000.wav`: Classic goldens renamed `tape-classic-*.wav` (unchanged bytes) and held to the old reference; new `tape-open-*.wav` regenerated; the PR carries the before/after harness report (THD/H2/H3/H5, peak, alias, flat-top fraction, CPU). `golden_abs 1e-6` kept.
- 512-substep reference in `suite.cpp` (the double chain with `h.tick_with(...,512)`): extended to the same bias, DC blocker, limiter and emphasis scale; tolerance `reference.max_error` 1e-4 kept; if the limiter's tanh needs a looser bound it is stated with its reason, not loosened by default. `test_tape.cpp` gets bias cases: offset zero equals today's output exactly; `M0` subtraction gives zero output at zero input; H2 > floor.
- Latency: every configuration reports the oversampler latency; default new instance latency = eco's; old state with quality off reports 0; test through `set_latency`.
- Runtime: suite under 60 s with `SONORA_DSP_QUICK=1` (reference render stays the heavy part: Open adds one more reference render, cut by fewer tones; measure and report).
- `tools/local-ci.sh --dry-run` output pasted in the PR.
Acceptance: `tools/build-slot.sh tools/micro-build.sh` for the diff, then `ctest -L dsp -R 'tape'` with `SONORA_DSP_QUICK=1`, time reported.

## 8. QA  (tester)
Render with a tool (not committed) into `/tmp/claude-1000/s/584838638780/scratchpad/tape-audio/` (the dsp-engineer runs the same harness into a path the lead names): for guitar-like DI, a drum loop and a 1 kHz sine at -18/-12/-6/0 dBFS: before (Classic) and after (Open), at drive 0, 6, 12 and the three tuning variants (soft/medium/warm, section 12), 48 kHz 24-bit wav, plus spectra PNG. The owner listens and chooses the variant; the chosen row goes into the ADR. Scenarios: load an old session (Classic kept, same render as before bit for bit); new instance defaults; drive sweep without zipper; quality change at run time; motion on.

## 9. Quality checks
RTSan/ASan on the tape tests (the PR gate's micro build); rt-safety-auditor on `process()` additions (no alloc, state only; `tanh` and the DC blocker are plain arithmetic, no denormal loops: the existing denormal test stays); CPU: eco must still meet class B (`cpu.held`), p999_kernels 1.66 retained or re-measured with the added blocker and tanh (about +2 flops per sample, expected within noise; UNVERIFIED until `--cpu-calibrate`; if over, the tanh limiter is swapped for a cheaper rational soft limiter; the dsp-engineer chooses and records). File sizes: `suite.cpp` and `tape.cpp` are near/over 500 lines: split in the same PR if grown past (open voicing into its own file). code-reviewer focus: Classic unchanged bit for bit; DC; state save/load. Docs: `brain/research/native-tape-n2.md` section on bias and Open voicing; help pages.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md` (no wall-clock, QUICK mode), `gates-and-checks.md` (no bar loosened to get green; every change of a bar in the PR with its measurement), `agents-and-models.md`.

## 11. Dependencies and order
One PR end to end (ADR, DSP, param, UI text, tests, goldens). Order inside the branch: researcher measurement (A) -> DSP (B) -> tests and goldens (C) -> UI/help (D, parallel to C).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A. Measure alias at eco/standard 5/8/19 kHz and prototype THD/H2/H3 for 3 knob variants; before/after renders | researcher | M | low | sonnet | tape-soft/measure | origin/main | scratch only, `brain/research/native-tape-n2.md` |
| B. Open voicing DSP + voicing param + state load rule + ADR-0369 | dsp-engineer | L | med | sonnet | tape-soft/dsp | origin/main | `common/dsp/{include/sonora/dsp/tape.h,src/tape.cpp,src/tape_solve.h}`, `plugins/native/tape/{include,src}`, `tape_response.cpp`, ADR |
| C. quality.json bars, suite + reference extension, goldens, latency and DC tests | tester | M | med | sonnet | tape-soft/tests | B | `plugins/native/tape/{quality.json,tests/*}`, `common/dsp/tests/test_tape.cpp` |
| D. Voicing control and help texts (en, pt) | ui-engineer | S | low | haiku | tape-soft/ui | B | `docs/plugins/help/tape.json`, `site/data/help*/tape.json`, editor row |
Risk reasoning: one plugin, so at most med; the shared `common/dsp/tape.h` is consumed only by tape (grep above), so a mistake breaks only AS Tape; Classic bit-for-bit test is the guard. Reviews at sonnet or above.
Integrator: the lead names one (dsp-engineer owns B and merges C and D into the feature branch).
Single PR title: "AS Tape: soft even+odd harmonics, open top end, Voicing (Classic/Open) (ADR-0369)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Old sessions | Keep the old sound via Voicing = Classic when the state lacks it; fallback all move to Open if the state loader cannot (verify first) |
| New instance quality | eco (2x); standard if eco misses 19 kHz bar |
| Bias | field offset d = 0.12 a, constant, 3 Hz DC blocker, `M0` subtracted |
| Tuning knobs for the owner (variants soft / medium / warm) | d 0.08/0.12/0.18; k 0.15/0.18/0.25 a; c 0.92/0.90/0.85; kFieldScale 1.0/0.8/0.6; alpha 0.10; ceiling c 0.95; emphasis scale 0.6/0.5/0.4; DC blocker 3 Hz. Medium is the start; the owner picks by listening |
| Bias as a user control | Fixed (a "Bias" knob is a follow-up if the owner wants it) |
| -18 dBFS under the knee "at every drive" | Held for drive <= 6; higher drive saturates by design, stated in the ADR |
| Pre-emphasis | Open scales tau by 0.5, inverse de-emphasis exact |
| Eco CPU with blocker and soft limiter | Expected within class B; verify with `--cpu-calibrate`, report the figure |
| Numbers in section 7 | Targets; the bars are frozen from the first measured Open run, the owner's ear decides the final timbre |
Unverified: loader behaviour for a missing param; eco 19 kHz alias; CPU of the additions; the H2/H3 levels (computed from a tanh model, not measured on this loop).

## 13. Done =
- [ ] ADR-0369 and param contract in the feature branch
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR), suite under 60 s with QUICK
- [ ] QA renders listened to and variant chosen by the owner (waits on the owner if not yet; the PR may say so)
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
