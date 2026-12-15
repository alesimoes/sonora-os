# Plan: native-sub - AS Sub, a sub-harmonic generator for bass and kick

Status: approved   (default for every open question in section 12 is taken)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-15
ADR: none new. ADR-0011 (plugin suite, §1.5 latency, §3 quality bar, §3.5 CPU,
amendment 3 zero default latency) governs; the DSP reasoning lives in the
processor header and `quality.json`, as for every native processor.
Owner request (2026-12-15): found missing while mixing a metal song toward a
reference; the mix's 25-60 Hz band sits about 4 dB under the reference.

## 1. Goal and user experience  (architect)

The user inserts AS Sub on the bass or kick track, plays, and turns Amount up
until the 25-60 Hz band reaches the reference. The face shows the tracked
fundamental ("Tracking 82 Hz", or "--" when nothing is tracked) and a sub
level meter. "Listen" solos the generated sub to set Low-pass by ear.

What it does: band-limits the input to the Range band (default 60-125 Hz),
tracks the fundamental's period from interpolated zero crossings with
hysteresis, runs a sine oscillator at half that frequency (phase re-locked
every second crossing, so the octave below is a pure sine, never a divided
square whose 3f/2 product would land in 60-125 Hz), scales it by the band's
envelope times Amount, low-passes it (Low-pass, 4th order) and adds it to the
untouched dry signal. Mono processor; a stereo instance tracks L+R and adds
the same sub to both channels.

Out of scope: pitch-shifting the whole bass, tracking above 125 Hz by default
(the Wide range goes to 160 Hz), MIDI-triggered sub (a kick sample trigger is
a different plugin), automatic matching to a reference (TonalTrim/TonEmatch).

Acceptance: section 7 bars; `ctest -R native_sub` green; a new instance
reports `latency() == 0` (ADR-0011 amendment 3) at 44.1/48/96 kHz, and the
measured latency equals it.

## 2. Design  (visual-designer)

Faceplate spec (skill `faceplate-design`, rule design-faceplates): after the
classic 1U sub-harmonic synthesiser racks of the 1980s-90s, redrawn from
scratch, no maker name or logo. 1U rack, matte charcoal panel (0xff23232a),
deep violet accent (0xff5b3fa0), cream legends (0xffe9e2cf), "AS Sub" top
left in Title Case, subtitle "SUB HARMONIC SYNTH". Left to right: Range
three-position rotary switch, Amount large knob (dB scale), Low-pass knob
(Hz), Mix knob, Listen latching button with an amber lamp, then a 10-LED
vertical sub-level bar and a 3-digit seven-segment "tracking Hz" readout.
Deliverables: spec section in `docs/design/faceplates/as-sub.md`; the rack
entry in `ui/qt/src/plugin_face_racks.cpp`. Screenshots are not committed.
Acceptance: `test_faceplates` lists AS Sub with every parameter bound.

## 3. Contracts and integrations  (architect + owner engineer)

N/A - no shared contract changes. The processor uses the existing
`sonora::native::Processor` SDK and the existing telemetry channel (the
`TELEMETRY` flag of `sonora_native_plugin`, as the limiter and de-esser).
Reserved identifiers (checked against main 2026-12-15, no collision):
- processor id / URI stem `org.sonora.sub`; directory `plugins/native/sub`
- display "AS Sub"; VST3 `UID SNsh`, `MONO_UID SMsh` (SNsh/SMsh unused;
  SNcp is the compressor, do not use)
- LV2 category `lv2:FilterPlugin` (it processes an input, not a generator
  without one); VST3 `Fx|Filter`
- ctest names `native_sub`, `native_sub_*`; plugin group "Bass" if it exists
  in `ui/qt/src/plugin_groups.cpp`, else "Filter".
Parameters (ids never change with a name):
| id | range | default |
|---|---|---|
| `amount` | -24..+6 dB (sub level relative to the tracked fundamental) | -6 dB |
| `range` | choice Tight 60-90 / Normal 60-125 / Wide 45-160 Hz | Normal (1) |
| `lowpass` | 30..120 Hz | 80 Hz |
| `mix` | 0..100 % (0 = dry, 100 = dry + sub at Amount) | 100 % |
| `listen` | off/on (output = sub only) | off |
Telemetry: `track_hz` (0 when not locked), `sub_db`.

## 4. DAW core  (rt-engineer)

N/A - no engine, model or session change; the host loads it like any native
processor.

## 5. Plugins, DSP, host  (dsp-engineer)

Deliverables: `plugins/native/sub/{CMakeLists.txt, include/sonora/native/sub.h,
src/sub.cpp, src/sub_tracker.{h,cpp}, src/sub_osc.{h,cpp}, quality.json,
tests/suite.cpp}`; each file under 500 lines. Discovery is automatic (the
directory glob in `plugins/native/CMakeLists.txt`), so no build-system edit.
RT: every filter, the tracker and the oscillator are sized in `prepare`; no
allocation, lock, log or throw in `process`; FTZ/DAZ via
`common/dsp/denormals.h`; parameter changes smoothed (`smoothing.h`).
Silence: a band envelope under -70 dBFS fades the sub out over 20 ms and
holds the oscillator at zero, so silence in gives exact silence out.
Rate independence: every coefficient derives from the sample rate.
CPU: class A (§3.5) at every rate; it is a few biquads and one oscillator.
Latency: 0 at every setting (causal tracker, dry path untouched); declared
in the descriptor and measured by the suite.
Acceptance: section 7 passes.

## 6. UI  (ui-engineer)

Rack entry in `ui/qt/src/plugin_face_racks.cpp` (section 2), faceplate binding
in `ui/qt/src/plugin_faceplate.cpp`, group in `plugin_groups.cpp`, description
in `plugins/native/format/src/dpf/plugin_description.h`, help in
`site/data/help/sub.json`, `site/assets/help/sub.json`,
`site/data/help-pt/sub.json`. Telemetry drives the LED bar and the Hz readout.
Acceptance: `ctest -R 'test_faceplates|test_plugin_groups'` green.

## 7. Tests  (tester)

`plugins/native/sub/tests/suite.cpp` via `sonora_native_quality_test(sub)`
(target `native_sub`, reachable from `sonora_portable`), run with
`SONORA_DSP_QUICK=1`, under 60 s Release. Bars in `quality.json`:
1. 82 Hz sine at -12 dBFS, Amount 0 dB, Low-pass 120 Hz: the 41 Hz bin of
   the output (Hann FFT, read after 0.5 s) is -12 dBFS minus the analytic
   low-pass response at 41 Hz, within 0.5 dB; 123 Hz product under -50 dBc.
2. Bass fixture (synthesised in the suite: saw notes E1-A1 high-passed at
   65 Hz, so no 25-60 Hz content): with Amount -6 dB, 25-60 Hz band energy
   rises by at least 10 dB and 60-120 Hz changes by at most 1 dB.
3. Latency: impulse and chirp measure equals `latency()` (0) at every rate.
4. Silence in -> every output sample exactly 0.0 after the 20 ms fade.
5. Denormals: decaying tail to -300 dB, process time ratio under 1.2.
6. 44.1, 48, 96 kHz: tests 1-2 pass at each.
7. Zipper on Amount/Low-pass/Mix under -60 dBFS; hot input (+12 dBFS squares)
   finite and bounded; CPU class A p99.9.
Labels: the module label from the root `CMakeLists.txt`; not `slow`.

## 8. QA  (tester)

Insert on a bass DI and on a kick, sweep the notes E1-B1, check tracking
readout, no audible flutter on note changes, Listen solo, bypass level-match.
Owner's goal check: on the metal mix, Amount near -6 dB brings 25-60 Hz up
about 4 dB (Measure plugin band readout), reported, not barred.

## 9. Quality checks

rt-safety-auditor on `src/`; RTSan via the micro build; CPU class A;
no file past ~500 lines; code-review focus: tracker robustness on note
transitions and octave errors (tracking a 2nd harmonic of a 41 Hz note).

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order

No contract PR. Design spec -> DSP and UI in parallel -> integrator -> one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A faceplate spec | visual-designer | S | low | haiku | native-sub/design | origin/main | docs/design/faceplates/as-sub.md |
| B processor + suite | dsp-engineer | L | med | sonnet | native-sub/dsp | origin/main | plugins/native/sub/** |
| C face, group, help | ui-engineer | M | med | sonnet | native-sub/ui | A | ui/qt/src/plugin_face_*.cpp, plugin_groups.cpp, plugin_description.h, site/**/sub.json |
| D QA + review | tester / code-reviewer | M | med | sonnet | - | integrated branch | - |
Integrator: dsp-engineer of slice B.
Single PR title: "native: AS Sub sub-harmonic generator (processor, faceplate, tests)".
Delivery grouping (native track): AS Sub and AS Clip are two items, two PRs,
landing in this order (AS Sub first: it serves the owner's stated band goal).
They share only registration lists (face racks, groups, descriptions); AS Clip
rebases its slice C on AS Sub's merge.

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Tracker octave errors on bright bass (2nd harmonic stronger) | Range band-pass 4th order plus a period-continuity check (reject a period jump of 2x for 30 ms); measured by test 2 and QA |
| Amount meaning: relative to the fundamental or absolute | Relative (dB under the tracked fundamental); it follows the playing dynamics |
| "dry/wet" when wet without dry would remove the bass | Mix blends dry to dry+sub; Listen gives sub only |
| Stereo instance | Track L+R, add the same mono sub to both |
| Unverified: 4 dB gain in the owner's mix at Amount -6 dB | Assumption; QA measures it on the owner's mix and reports |
| CPU class letter | A; if the measured p99.9 misses it, report and set the class from the run |

## 13. Done =
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
