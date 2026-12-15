# Plan: native-clip - AS Clip, a transparent peak clipper before the limiter

Status: approved   (default for every open question in section 12 is taken)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-15
ADR: none new. ADR-0011 (§1.5 latency, §3 quality, §3.5 CPU and eco mode,
amendment 3 zero default latency) and ADR-0357 (first-order ADAA,
`common/dsp/adaa.h`) govern.
Owner request (2026-12-15): lower the crest factor ahead of the master limiter
so the limiter stops pumping, on a metal mix.

Existing function checked (grep clip/saturator/limiter in plugins/native):
- AS Saturator's "hard" shape clips, but at 1/drive with the drive divided out
  afterwards, no ceiling in dBFS, no gain-reduction meter, and its soft shapes
  are nonlinear from zero (not transparent below the threshold).
- AS Limiter's instant mode is gain-riding, not clipping (it lowers the whole
  waveform around a peak: the pumping the owner wants to avoid).
Neither is a clipper with a ceiling, a linear region and a GR meter. Adding a
"clip" mode to the saturator would change its parameter meaning per mode and
its quality.json bars; a separate small processor is cheaper to keep. So:
a new plugin, reusing `common/dsp/oversampling.h` and `common/dsp/adaa.h`;
no code is moved out of the saturator (refactor and feature never share a PR).

## 1. Goal and user experience  (architect)

Insert AS Clip on the master before AS Limiter. Set Ceiling (default -1 dBFS),
raise Input until the GR meter flickers 1-3 dB on drum hits; the limiter then
does less. Softness rounds the knee; the signal below the knee is exactly
untouched. Out of scope: multiband clipping, true-peak ceiling (the limiter
after it owns true peak), loudness targets.
Curve: identity up to the knee start k = ceiling * 10^(-softness*6 dB/20);
from k to the ceiling a C1 polynomial knee reaching the ceiling with zero
slope; flat at the ceiling beyond. Softness 0 = hard clip.
Acceptance: section 7 bars; `ctest -R native_clip` green; a new instance
reports `latency() == 0`.

## 2. Design  (visual-designer)

After the classic 1U mastering clipper/converter-style units, redrawn: 1U,
black anodised panel (0xff141414), safety-orange accent (0xffe0662a), white
legends, "AS Clip" top left, subtitle "PEAK CLIPPER". Controls: Input knob
(dB), Ceiling knob (dBFS), Softness knob (%), Quality four-way switch
(Off/Eco/Std/High), Link button; a 12-segment horizontal GR meter (0 to -12 dB,
orange) with a peak-hold number, and an output peak readout.
Deliverables: `docs/design/faceplates/as-clip.md`; rack entry in
`ui/qt/src/plugin_face_racks.cpp`. Acceptance: `test_faceplates` lists AS Clip
with every parameter bound.

## 3. Contracts and integrations  (architect + owner engineer)

N/A - no shared contract change; existing SDK and `TELEMETRY` channel.
Reserved identifiers (checked against main 2026-12-15, no collision):
- processor id `org.sonora.clip`; directory `plugins/native/clip`
- display "AS Clip"; VST3 `UID SNcl`, `MONO_UID SMcl`
- LV2 category `lv2:LimiterPlugin`; VST3 `Fx|Dynamics`;
  group "Dynamics"
- ctest `native_clip`, `native_clip_*`
| id | range | default |
|---|---|---|
| `input` | 0..+18 dB | 0 dB |
| `ceiling` | -12..0 dBFS | -1 dBFS |
| `softness` | 0..100 % | 40 % |
| `quality` | choice Eco 2x / Standard 4x / High 8x / Off (ADAA, index 3) | Off |
| `link` | off/on (stereo: one curve drive per sample from max abs; on = no image shift) | off |
| `output` | -12..+6 dB, applied before the ceiling guard | 0 dB |
`link` default off: a clipper per channel is the classic behaviour and has no
pumping; link is offered for the image. Telemetry: `gr_db` (max per block,
measured as 20log(|out|/|in*gain|) at the clipped samples), `peak_db`.

## 4. DAW core  (rt-engineer)

N/A - no engine, model or session change.

## 5. Plugins, DSP, host  (dsp-engineer)

`plugins/native/clip/{CMakeLists.txt, include/sonora/native/clip.h,
src/clip.cpp, src/clip_curve.h, quality.json, tests/suite.cpp}`, each under
500 lines; discovery is automatic (directory glob), no build-system edit.
Chain: input gain -> (Off: ADAA curve at base rate | Eco/Std/High: oversampler
up -> curve -> down) -> output gain -> sample-peak guard (a hard clamp at the
ceiling, because the downsampling FIR rings past it) -> out.
Latency: Off 0 (ADAA's half-sample group delay is reported as 0, stated in the
header); others the oversampler's exact `latency()`, dry not needed (no mix).
RT: oversampler and ADAA state prepared in `prepare`; nothing allocates,
locks or throws in `process`; FTZ via `denormals.h`; smoothed parameters.
CPU: Off and Eco meet class B (§3.5, eco mode rule); Standard/High reported.

## 6. UI  (ui-engineer)

Rack entry, faceplate binding (`plugin_faceplate.cpp`), group
(`plugin_groups.cpp`), description (`plugin_description.h`), help
`site/data/help/clip.json`, `site/assets/help/clip.json`,
`site/data/help-pt/clip.json`. GR meter and peak readout from telemetry.
Acceptance: `ctest -R 'test_faceplates|test_plugin_groups'` green.

## 7. Tests  (tester)

`plugins/native/clip/tests/suite.cpp` via `sonora_native_quality_test(clip)`
(`native_clip`, reachable from `sonora_portable`), `SONORA_DSP_QUICK=1`,
under 60 s Release.
1. Crest: drum+bass fixture synthesised in the suite (kick, snare, saw bass,
   10 s, peaks at 0 dBFS, crest about 18 dB); Input +6 dB, Ceiling -1:
   crest factor falls by at least 4 dB while the RMS (pre-ceiling-normalised)
   moves under 0.5 dB at Standard.
2. Transparency: a -20 dBFS tone with Ceiling -1, softness 40 %: output equals
   input within 1e-6 (Off) and within the oversampler passband ripple (others).
3. Ceiling: every output sample <= ceiling (sample peak) at every quality,
   softness, rate, on squares at +12/+24 dBFS and on the fixture.
4. Aliasing: 5 kHz at -6 dBFS, Input +12 dB, 48 kHz, inharmonic energy
   20 Hz-20 kHz: Standard <= -80 dBc, High <= -90 dBc, Eco <= -60 dBc;
   Off reported, not barred (ADR-0011 amendment 3 §5). Bars set from the
   first run if a target misses, never above these by more than the measured
   figure plus 2 dB, and the PR states it.
5. Latency measured equals `latency()` at each quality, 44.1/48/96 kHz.
6. GR meter: on a +6 dB-over sine the reported `gr_db` is within 0.2 dB of
   the analytic curve's reduction.
7. Denormals ratio < 1.2; zipper on input/ceiling/softness < -60 dBFS; CPU.

## 8. QA  (tester)

On the owner's metal master: AS Clip -> AS Limiter, GR 2-3 dB; limiter GR
drops, no audible pumping, LUFS unchanged within 0.5 LU after limiter make-up.
Reported, not barred.

## 9. Quality checks

rt-safety-auditor on `src/`; RTSan via micro build; CPU class B for Off/Eco;
no file past ~500 lines; review focus: the knee's C1 join, the guard clamp
after the downsampler, ADAA ill-conditioned branch.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order

No contract PR. Spec -> DSP and UI in parallel -> integrator -> one PR.
Lands after native-sub (shared registration lists; slice C rebases on it).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A faceplate spec | visual-designer | S | low | haiku | native-clip/design | origin/main | docs/design/faceplates/as-clip.md |
| B processor + suite | dsp-engineer | M | med | sonnet | native-clip/dsp | origin/main | plugins/native/clip/** |
| C face, group, help | ui-engineer | M | med | sonnet | native-clip/ui | A, after native-sub merges | ui/qt/src/plugin_face_*.cpp, plugin_groups.cpp, plugin_description.h, site/**/clip.json |
| D QA + review | tester / code-reviewer | M | med | sonnet | - | integrated branch | - |
Integrator: dsp-engineer of slice B.
Single PR title: "native: AS Clip peak clipper (processor, faceplate, tests)".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Default Off (zero latency) aliases more | Amendment 3 forces it; Standard is one click; Off is reported |
| Ceiling sample peak or true peak | Sample peak; the limiter after it owns true peak |
| Output gain before or after the guard | Before: the ceiling always holds |
| Unverified: limiter pumping actually reduced on the owner's mix | QA measures limiter GR with and without, reports |
| Fixture: no committed drum+bass audio | Synthesised in the suite, deterministic seed |

## 13. Done =
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
