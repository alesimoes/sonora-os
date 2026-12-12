# Plan: native-dehum - AS De-Hum, a mains hum and buzz remover

Status: approved   (default for every open question in section 12 is taken)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-12
ADR proposed: ADR-0370 (coordinator reserves; 0369 tape and 0368 range transfer are the last used).
Owner request (2026-12-12, Portuguese, "haming" = hum): a plugin that removes the
hum of the guitar "at all frequencies, from 60 Hz up to the highest ones, up to 8k".

## 1. Goal and user experience  (architect)

Interpretation, recorded: mains hum and buzz = a fundamental at 50 Hz or 60 Hz plus
every harmonic (60, 120, 180 ... up to 8 kHz; 133 harmonics at 60 Hz, 160 at 50 Hz)
from single-coil pickups, ground loops and dimmers, removed from a recorded or live
guitar track without making the guitar hollow. Out of scope: broadband hiss (the gate
and a future denoiser), non-mains tones (monitor whine, a fan), crackle and clicks,
removing hum from a full mix. Confirm with the owner (section 12, Q1).

Flow: insert AS De-Hum on the guitar track (mono or stereo), pick Mains (Auto, 50, 60),
play or roll. Status lamp "Locking" -> "Locked 59.97 Hz, 133 harmonics". Hum falls away
within about 2 s of locking. "Listen" plays only what is removed, to set Depth and Top
without guessing. "Learn" (optional) locks faster from a hum-only passage (before the
first note).

Acceptance (a command checks each): section 7 bars; `ctest -R 'native_dehum'` green;
default instance reports `latency() == 0` (ADR-0011 amendment 3).

## 2. Design  (visual-designer, skill faceplate-design)

Own name `AS De-Hum` (Title Case, rule of 2026-12-07; no brand). Hardware look: a
rack-style "line conditioner / hum eliminator" panel, dark green-grey, cream legends,
one analyser window like a small oscilloscope strip (NOT a copy of any product).
Layout, left to right:
- Left: MAINS 3-way switch (Auto/50/60) and a lock lamp with the detected frequency
  in a 7-segment style readout (e.g. 59.97).
- Centre: comb window, 0-8 kHz log-free linear axis, a tick per removed harmonic whose
  height is the removed level (fed by telemetry, ADR-0011 section 2.6 pattern), so the
  owner sees 60/120/180... lit up. Top edge draggable marker = TOP.
- Right knobs: DEPTH (dB), TOP (1-8 kHz), WIDTH, ADAPT, TAPER; below them LEARN
  button, HOLD switch, LISTEN switch, BYPASS (latency-compensated crossfade, shared
  with other plugins).
Deliverables: `docs/design/faceplate-dehum.md` (spec as for `faceplate-tonaltrim.md`),
mockup under `docs/images/plugins/mockups/` only if the others have one (screenshots
are not committed). Acceptance: spec names every control id, range, default and unit.

## 3. Contracts and integrations  (architect + dsp-engineer)

No `contracts/` change. Everything rides existing seams:
- Processor behind `plugins/native/sdk` `Processor`; params by `ParamInfo`.
- Id `org.sonora.dehum`; LV2/VST3 through `sonora_native_plugin(dehum FACTORY make_dehum
  DISPLAY "AS De-Hum" UID SNdh MONO_UID SMdh VST3_CATEGORIES "Fx|Restoration" TELEMETRY)`
  (the existing ones still carry DISPLAY "Sonora Gate"; the faceplate/display name rule
  of 2026-12-07 is what applies to a new plugin; ids, URIs, UIDs never change after
  release). Check `SNdh`/`SMdh` unused (`grep -r SNdh`).
- Telemetry: harmonic-removed-level array and f0, same mechanism as gate/deesser
  response (`telemetry` flag); no new wire.
- Parameters (ids stable; state saved by explicit value, ADR-0011 amendment 3):
  `mains` choice Auto/50/60 (default Auto); `top` 1000-8000 Hz (default 8000);
  `depth` 0-60 dB (default 30; 0 = off); `width` 0.5-8 Hz of removal bandwidth around
  each partial, default 2 Hz (= the estimator's resolution, see 5.3); `adapt` 0.3-10 s
  (default 2 s); `taper` 0-12 dB per octave less depth above 2 kHz (default 0: the
  buzz is the point at 4-8 kHz; the owner can ease it if highs get dull); `mode`
  Track/Notch (default Track, section 5); `hold` bool; `listen` bool; `learn`
  momentary bool (not saved); `bypass`. `absent_value` for any param added later.
- ADR-0370 (travels with the code): the algorithm, the two engines, latency 0 default,
  CPU class, the bars. Add one line to `brain/INDEX.md`.
Reserved numbers: ADR 0370 (proposal); no protocol or format number.
Acceptance: `tools/pre-pr.sh` clean; ADR has Context/Decision/Rationale/Consequences/
Alternatives/Unverified.

## 4. DAW core  (rt-engineer)

N/A - no engine, model or session change. The processor runs in the plugin host like
any native plugin; the RT rules are enforced in section 5 and audited in section 9.
Insert, preset and catalogue integration are data (section 5.6).

## 5. Plugins, DSP, host  (dsp-engineer; plugin-engineer for packaging)

### 5.1 Why not a fixed comb or a plain notch bank
A comb or 133 fixed notches at n*f0 ignores that the guitar is also made of harmonics:
B2 (123.47 Hz) is 3.5 Hz from the 2nd mains harmonic (120), G2 98 vs 120 is wide but
the 3rd partial of E2 (82.4*3=247.2) is 2.5 Hz from 240, 246.9 (B3) is 6.9 Hz from 240
and every guitar partial lands within a few Hz of some multiple of 60 across 8 kHz.
A notch with Q 30 at 120 Hz is 4 Hz wide: it carves B2's 123.5 and rings (time constant
1/(pi*BW) ~ 80 ms at 120 Hz, a "hollow pulse" after every pick). A notch narrow enough
to spare notes (Q >= 100) rings for 250 ms and needs f0 exact to 0.1 Hz at 120 Hz and to
0.01 Hz at 8 kHz (n = 133), so a drifting mains (+-0.5 Hz) walks out of it. Notch bank
cost: 133 biquads x 2 ch ~ 2.7 kflop/sample ~ 13-17 us per 128-frame block scalar:
fits class A only barely, no headroom for adaptivity.

### 5.2 Default engine "Track": estimate the hum, subtract it (zero audio latency)
Hum is stationary; a played note is not. So the work that needs time (find f0, find each
partial's amplitude and phase) goes on an analysis path whose delay is harmless, and
the audio path only subtracts a synthesised copy of the estimated hum:
  y[t] = x[t] - g * sum_n a_n(t) cos(n*phi(t) + theta_n(t)),  n = 1..N(top)
Exactly a sinusoid per harmonic: a note 3.5 Hz away (B2 vs 120) sees only the
estimator's leakage, not a notch skirt, and nothing rings because nothing is a
resonator. A pick attack is not stationary so it never enters a_n.
- f0 tracker: Auto scores 49.5-50.5 and 59.5-60.5 Hz (comb-sum of bin magnitudes of a
  16384-point STFT, RealFft in `common/dsp/fft.h`), refines f0 to < 0.002 Hz by phase
  progression of the strongest low harmonics across hops, then follows drift with a
  slow PLL. The audio-path phase `phi` is a double accumulator advanced per sample.
- Per harmonic: a sliding lock-in (demodulate by e^{-j n phi}, complex one-pole with
  `adapt` time constant) gives a_n, theta_n; each partial also has its own tiny
  frequency-error term (n*df0 error is why 8 kHz is the hard end), updated slowly.
- Persistence gate: a partial is subtracted only with confidence = stability of its
  magnitude and phase over the last ~1 s (low variance). A note that coincides only
  briefly fails persistence and is kept (the owner's "kept if brief"). A sustained pure
  tone exactly on n*f0 for seconds IS hum by definition and is partly removed: say so
  in help text. Depth scales confidence into subtraction, never above `depth`.
- Silence guard: if the input is below the noise floor estimate everywhere, a_n decays
  (no model drift into nothing); null test (5.5) holds.
- `hold`: freeze a_n and theta tracking (f0 still follows) for known-stable hum.
- `learn`: on press, runs the tracker with adapt x 0.25 for 3 s then lands where it
  would have in ~10 s; for a hum-only lead-in. Saves nothing to session.
- Mono and stereo: one shared f0 and phi per instance (one mains), a_n/theta_n per
  channel (pickup/cable differ). Rates 44.1-96 kHz: N = floor(min(top, 0.45*fs)/f0),
  a_n table sized at prepare for 160 (50 Hz at 8 kHz) x 2 ch.
- Cost: per sample, per harmonic one complex rotate (e_n = e_{n-1}*e_1, double,
  re-seeded from sin/cos(n*phi) once per block to stop recurrence drift) plus the
  lock-in update at a decimated rate (every 8th sample is enough for Hz-scale
  bandwidth; to be measured) ~ 133 x ~6 flop. Target class B (p99.9 <= 60 us, max
  <= 150 us at q128, 48 kHz stereo, ADR-0011 3.5). STFT runs one hop per ~85 ms
  amortised over blocks (FFT of 8192-16384 split into slices; never one big call on a
  128-frame block).
- Eco quality (ADR-0011 3.5 rule): `mode` Track has Quality High (every sample update)
  and Eco (updates every 32nd sample, harmonics above 4 kHz updated every 4th block);
  default Standard. Whichever of them does not meet class B is gated off and reported,
  never shipped over budget.

### 5.3 Second engine "Notch": immediate and simple
Cascade of N Sonora `biquad.h` notches at n*f0 using the same f0 tracker, Q from
`width`, depth from `depth` (a notch with finite depth, not a null). Why ship it: it
works from sample 0 (no lock wait), it is the reference the tests compare Track to, and
it is the audible fallback if the owner finds Track's convergence too slow live.
Default is Track. Ringing, B2-type carving and cost (above) are documented in help
text. Notch also reports latency 0.

### 5.4 Real-time rules (checked by auditor)
Prepare allocates: STFT buffers, window, a_n/theta_n/e_n tables, scratch for N max.
`process()`: no allocation, lock, IO, throw; no logging; denormals flushed
(`denormals.h`); parameter smoothing via `smoothing.h`; `learn` and `hold` arrive as
atomics. No exception from std::complex (use plain doubles). `SONORA_RT` on every
audio entry.

### 5.5 Latency
Track and Notch report 0 samples; the analysis lag is not audio latency but shows as
"Locking" time. Offline bounce: the engine has no pre-roll for plugins, so a bounced
take hums for its first ~2 s unless Learn/Hold or a hum-only lead-in is used. Decision
(Q3): ship that and document it; a future "pre-roll N s" host feature is a separate
item. If the owner insists on instant offline results, add an explicit Look-ahead mode
(STFT lag, PDC-reported, ADR-0011 section 1.5) in a second PR.

### 5.6 Integration
- Catalogue/scan: add to the native plugin list the way `gate`/`deesser` are
  (`plugins/native/CMakeLists.txt`, `ui/qt/src/plugin_face_racks.cpp` faceplate rack,
  `ui/qt/tests/test_plugin_groups.cpp` group, `engine/control` mix-planner needs no
  change: not a mixing processor). Group: Restoration (new) or Dynamics/Utility
  (default Utility if a new group costs a UI test change; section 12 Q5).
- Presets (own names): "Guitar 60", "Guitar 50", "Buzz Heavy" (depth 45, adapt 1.2 s),
  "Gentle Keep" (depth 20, taper 6, top 5 kHz), "Bass Rig 60".
- Help: `docs/plugins/help/dehum.json` (schema as `deesser.json`), `site/data/help/dehum.json`,
  user doc page next to `docs/user/`.
- Public site: the plugin name must be listed exactly as the site lists it. The site
  entry does not exist; it lives in `site/index.html` (`.pgrid` figure list with
  `data-help="dehum"`), `site/assets/plugins/dehum.webp` and the i18n keys. NEEDED IN
  THE SAME PR; note the site still prints names in the older caps style (AS-GATE); the
  2026-12-07 rule says `AS De-Hum`: coordinator confirms which spelling the site gets.
- Existing assets: no committed real guitar stems were found (search `*.wav` in
  `test-assets`/`assets`: none to rely on); do not commit private audio.

Deliverables / paths: `common/dsp/include/sonora/dsp/hum_tracker.h` (+src; f0 and
lock-in; neutral, no platform header), `hum_synth.h`, `plugins/native/dehum/{CMakeLists.txt,
quality.json, include/sonora/native/dehum.h, src/dehum.cpp, src/dehum_track.cpp,
src/dehum_notch.cpp, src/dehum_response.cpp}`; each file under ~500 lines.

## 6. UI  (ui-engineer)

Faceplate editor per section 2, bound to the section 3 parameter ids and the telemetry
array (comb window, lock lamp, readout), in `ui/qt/src/` as the other native faceplates
(`plugin_face_racks.cpp` registration; one new `*_face_dehum.cpp` file, same pattern as
`mix_face_sibila.cpp`). LEARN is a momentary button; LISTEN is a switch. Acceptance:
`ui/qt/tests/test_faceplates.cpp` entry builds the editor and every control id of
section 3 is bound; `plugins/native/editor_tests` entry; no brand, own artwork.

## 7. Tests  (tester)

Target names `native_dehum` (quality suite via `sonora_native_quality_test(dehum)`,
class B in `quality.json`) and `dsp_hum_tracker` (neutral unit tests), both reachable
from `sonora_portable` (`plugins/native/CMakeLists.txt` collects common/dsp and
plugins/native) and in the CI Portable `--target` list; ctest labels wired in the root
label function. `SONORA_DSP_QUICK=1`: each suite < 60 s Release, signals <= 12 s at 48 kHz.
Synthetic signal (`tests/signals.h`): guitar-like (Karplus-Strong plucks and sum of
decaying harmonic partials, notes E2 82.4, A2 110, B2 123.47, B3 246.9, E4 329.6) plus
hum f0 in {60, 50} with 133/160 harmonics, amplitudes falling ~1/n then a flat buzz
floor, levels -40, -30, -20 dBFS (fundamental). Bars (initial, to be fixed by the first
measured run and written into `quality.json`, never loosened after):
1. Hum reduction per harmonic n = 1..N after settling 4 s: >= 30 dB at depth 40, every
   harmonic up to 8 kHz (report the table, bar the minimum), Track; Notch >= 30 dB.
2. Guitar notes: 123.47 Hz and 246.9 Hz sustained notes lose < 0.5 dB (single-bin
   level over a 1 s window, hum present, vs hum absent reference); same for E4.
3. Pick attacks unharmed: residual (y - clean guitar) at the attack onsets <= -50 dB
   re attack peak, no pre/post ringing: Track; Notch reported only (it rings).
4. Null: no hum, output equals input within -90 dB (RMS of difference) for Track and
   Notch at default and at depth max.
5. Drift: f0 ramped 59.5 -> 60.5 Hz and 49.5 -> 50.5 at 0.1 Hz/s; reduction at 8 kHz
   (n = 133) within 6 dB of the static result; lock lamp (telemetry f0) within 0.01 Hz.
6. Auto picks 50 vs 60 correctly on both signals in <= 3 s.
7. Latency: `latency() == 0` at default for mono/stereo at 44.1/48/88.2/96 kHz
   (`native_default_latency` must list it); bypass crossfade.
8. Zipper sweeps (class A list pattern) on depth, top, width; denormal ratio;
   determinism / golden file; state round-trip; stereo channel independence.
9. CPU: bench in `tests/bench_dehum.cpp` as `bench_tonaltrim.cpp`, p99.9/max per block.
10. Real stems: optional test reading `SONORA_DEHUM_WAV` (owner path, off by default,
    not in CI): prints before/after RMS in 50/60 harmonic bins only.
Acceptance: the commands and their output are pasted in the PR; any not run is
"unverified".

## 8. QA  (tester)

Scenarios: (a) 60 Hz guitar with a known buzz loop, Track vs Notch A/B; (b) insert on a
live input monitoring path, change Mains while playing; (c) session save/load keeps
params; (d) stereo track; (e) bounce with and without Hold; (f) sample rate switch
44.1 <-> 96; (g) Listen output contains no note energy beyond the hum comb.
OWNER AUDITION (the sound needs the owner's ear; bars cannot say "hollow"): the
tester renders, outside git, `~/sonora-audition/dehum/` before/after WAV pairs
(Track depth 30/45, Notch, Listen) for the same stems; the owner supplies a short
guitar clip with hum (private, never committed) and the tool runs the plugin offline
over it (`plugins/native/tools` render path if it takes a WAV; otherwise
`SONORA_DEHUM_WAV` bench). Owner listens in the app or those WAVs and reports "hollow",
"too slow", "still buzzing above N kHz"; defaults (depth, adapt, taper) are tuned from that.

## 9. Quality checks

ASan, TSan, RTSan on `native_dehum` and `dsp_hum_tracker` via the micro build (RT path);
rt-safety-auditor on `process()` and the analysis slice scheduler; CPU class B proof in
the PR; file sizes < ~500; code-reviewer focus: phase accumulator precision (double,
re-seed), recurrence drift, silence guard, state save/restore, harmonics cap at Nyquist
and 160 table size; docs: help json, user page, `brain/INDEX.md`, site entry; screenshots
not committed.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md` (no wall-clock waits: tests
drive samples, not time), `gates-and-checks.md` (no loosened bars), `design-faceplates.md`,
`agents-and-models.md`. Neutral modules take no platform header (ADR-0008).

## 11. Dependencies and order
Research spike first (researcher, one evening, hands the numbers to the dsp-engineer),
then DSP core -> {plugin packaging, faceplate spec} -> {UI, tests} -> docs/site -> one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| R0 f0/lock-in feasibility (python/C++ scratch on synthetic and the owner clip, output a note in `brain/research/native-dehum.md`) | researcher | M | low | sonnet | feature/dehum-research | main | brain/research |
| S1 `common/dsp` hum tracker + synth + Notch + `dsp_hum_tracker` tests | dsp-engineer | L | med | sonnet | feature/dehum-dsp | main | common/dsp/** |
| S2 plugin `plugins/native/dehum` params, telemetry, packaging, quality.json, native_dehum suite | plugin-engineer | M | med | sonnet | feature/dehum-plugin | S1 | plugins/native/dehum/** |
| S3 faceplate spec | visual-designer | S | low | haiku | feature/dehum-design | main | docs/design |
| S4 editor + catalogue/group registration | ui-engineer | M | low | sonnet | feature/dehum-ui | S2,S3 | ui/qt/** |
| S5 tests bars, CPU bench, optional real-stem test | tester | M | med | sonnet | feature/dehum-tests | S1,S2 | plugins/native/dehum/tests |
| S6 help/user docs, site entry, presets | docs | S | low | haiku | feature/dehum-docs | S2 | docs/, site/ |
No slice is high risk: one plugin; the RT path is the plugin's own processor, not the engine core. If the spike shows Track cannot lock to drift at 8 kHz, S1 becomes opus only for the tracker (escalation, owner rule: fable only after).
Integrator: integrator agent merges sub-branches into `feature/dehum`.
Single PR title: "AS De-Hum: mains hum and buzz remover, 50/60 Hz and harmonics to 8 kHz (ADR-0370)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Q1 Is "hum" mains hum+buzz with harmonics (not hiss)? Guitar only, or any track? | Yes, mains hum/buzz; any mono/stereo track, help text aimed at guitar. |
| Q2 Can f0 be tracked to <0.002 Hz so n=133 stays in the removal band? (assumption, unmeasured) | Spike R0 measures on synthetic drift and the owner clip; if it fails, Track's top is capped where it works (say 4 kHz) and Notch covers above with a wider width, stated in the ADR. |
| Q3 Convergence time live/offline (~2 s) acceptable vs STFT look-ahead latency | Zero latency default; Learn/Hold; look-ahead mode a follow-up only if the owner asks. |
| Q4 Real buzz is not perfectly harmonic (dimmer spikes, gap) at 4-8 kHz: do per-partial lock-ins hold? | Unverified; measured on the owner clip in R0 and by the audition set. |
| Q5 Plugin group name and default display | Utility group, `AS De-Hum`; coordinator confirms site spelling. |
| Q6 CPU: 133 harmonics x 2 ch vs class B | Measure; Eco mode (5.2) or lower default top if it misses; never ship over budget. |
| Q7 Disk throughput/PipeWire | N/A, no disk or PipeWire path. |
| Q8 Sustained note exactly on n*f0 partially removed | Accepted, documented. |

## 13. Done =
- [ ] research note R0 merged into the feature branch, assumptions of Q2/Q4 recorded in ADR-0370
- [ ] contract PR: N/A (no contract), ADR-0370 travels with the code
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done and the owner's audition set rendered outside git
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
