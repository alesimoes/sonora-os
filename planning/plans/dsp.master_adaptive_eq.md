# Plan: dsp.master_adaptive_eq - Adaptive master EQ (+/-3 dB, per-hop, play = bounce)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-21
Owner request 2026-11-21: a "smart" parametric EQ on the Master that, while
playing and in the bounce, measures what is in excess or missing every few ms
and corrects it, never more than 3 dB per band; larger corrections come from
the static chain above (Master Assistant). Research note:
`brain/research/2026-11-21-adaptive-eq.md`.

Working name: **Sonora Tonal Trim** (own name, no brand; plugin id
`sonora.tonaltrim`, dir `plugins/native/tonaltrim`).

## 1. Goal and user experience  (architect)

The user inserts Tonal Trim as the LAST processor before the master limiter
(or after the Master Assistant chain). It listens continuously, compares the
short-term spectrum with a target shape and nudges 24 bands up or down by at
most 3 dB, every 2.67 ms. The same thing happens in playback, real-time bounce
and offline bounce (bit-identical for the same input).

Flows:
1. Insert -> default target "Neutral (pink-tilt -4.5 dB/oct)" -> play: band
   bars move around 0; on a pink-noise test it stays ~0.
2. Target menu: Neutral / Master Assistant destination curve (ADR-0318, read
   from the last `MasterReport`) / From reference (long-term spectrum file
   ADR-0072, never the audio) / Preset (library, `ai.presets_agent`).
3. Controls: Depth, Speed, Range (fixed hard ceiling 3 dB, user can lower to
   0.5), Low/High frequency limits, Tonal vs Peaks balance, Stereo Link/M-S,
   Quality (Live/High), Bypass, A/B with matched loudness.
4. If a band sits on the ceiling for > 4 s of the last 10 s, the editor shows
   "Band X needs more than 3 dB: fix it in the chain above / run Master
   Assistant". Nothing is sent automatically.

Boundary: `ai.mix_balance` = per-track static moves; `ai.master` (ADR-0318)
= diagnosis, loudness and the static chain (any correction > 3 dB);
Tonal Trim = final dynamic refinement only, never loudness.

Out of scope: learned target model (phase 2, optional), multichannel/surround,
automatic chain edits by this plugin, anything above 3 dB.

Acceptance: QA scenarios of §8 pass; owner listening in `planning/FINAL-ACCEPTANCE.md`.

## 2. Design  (visual-designer)

Faceplate (skill `faceplate-design`): a hardware-like graphic-EQ face, 24
vertical LED-style bars centred at 0 (+/-3 dB scale), a thin overlay of
measured-minus-target, a ceiling lamp per band (lit when saturated), knobs
Depth/Speed/Tonal-Peaks, two frequency-range handles, target selector,
Live/High switch, matched A/B button. Own look, no brand reference.
Deliverables: `docs/design/tonaltrim.md` (spec, no committed screenshots).
Acceptance: spec reviewed by ui-engineer; uses only meters/curves of §3.

## 3. Contracts and integrations  (architect + plugin-engineer)

Decision: **no protocol, wire or session change**. Existing seams suffice:
- Live band gains: `PluginCurveInfo` slot 0 "applied" (24 points, dB);
  slot 1 "excess" (measured - target, 24 points). Limit is 2 curves x 128
  points (`wire.h` kMaxPluginCurves/kMaxCurvePoints): fits.
- Meters (<= 8, ADR-0298): in/out peak, "sat" (count of saturated bands),
  "trim_rms" (RMS of applied gains, dB). Fits.
- Target curve: an SDK file slot (`sonora/native/files.h`) "target" holding a
  JSON shape `{bands_hz[], db[]}`; saved with plugin state. The Master
  Assistant writes the same JSON from `MasterReport` (ADR-0318 27 x 1/3 oct;
  resampled to our 24 ERB bands by log interpolation, mean removed).
- Parameters in the static table (`param.h`), automatable; `quality` is the
  one `reconfigures` parameter (latency changes only at prepare, ADR-0011 §1.5).
- Latency declared through the SDK (PDC, ADR-0011 §1.5 / plugins.graph.pdc).

Reserved numbers: **ADR-0333** "Tonal Trim: adaptive +/-3 dB master EQ"
(Proposed, travels with the DSP slice). ADR-0334 held in reserve for a later
learned-target model only. Protocol: stays **108** (checked on main
2026-11-21, `messages.h` kProtocolVersion = 108); none reserved since no
wire change (if #1131 lands first, still none needed). No format version.
Since there is no contract change, there is no separate contract PR: the
first slice carries ADR-0333 with code.

Acceptance: `tools/pre-pr.sh` ADR-number check clean; no diff under `contracts/`.

## 4. DAW core  (rt-engineer)

N/A - no engine change. Bounce offline (ADR-0305) and `RealTimeBounce` already
call the same plugin `process()`; determinism is the plugin's job (§5).
rt-engineer only reviews (rt-safety-auditor) the plugin.

## 5. Plugins, DSP, host  (dsp-engineer)

Architecture (ADR-0333 records it):

**Internal fixed grid.** All analysis/gain decisions run on an internal hop
H = 128 samples at 48 kHz (2.67 ms; H scales with rate to stay ~2.67 ms:
64 @ 24k... 256 @ 96k), independent of host block size. Host blocks are fed
into a pre-allocated input FIFO; a hop is processed whenever H samples are
present. State = pure function of the input sample stream since `reset()`.
Hence block 32/64/512/odd sizes give bit-identical output (same float op
order, no block-size-dependent smoothing). Parameter changes are applied at
hop boundaries only (quantised to the hop), which keeps determinism.

**Analysis.** STFT, Hann window, N = 2048 (42.7 ms) in High, 1024 (21.3 ms)
in Live; hop H (overlap 93.75% / 87.5%). `RealFft` with plan made in
`prepare()`. Power spectrum -> 24 ERB-spaced bands, 30 Hz-16 kHz (triangular
weights precomputed). Physically: decisions every 2.67 ms, but each sees
21-43 ms of audio; frequency resolution 23 Hz (High) / 47 Hz (Live), so the
lowest bands (30-80 Hz) are coarse and get slower time constants. "Every ms"
with fine frequency resolution is not physically achievable; this is the
honest compromise.

**What "excess/missing" means.** Band level L_b (dB), shape-normalised:
subtract the loudness-weighted mean over active bands (shape, not level).
Two time scales:
- Tonal (slow): exponential average of L_b, tau 3 s -> d_slow = target_b - avg_b.
- Peaks (fast): excess over the frequency-smoothed own spectrum (local trend,
  +/-1 band) and over the slow average: d_fast = -(max(0, L_b - trend_b - 1 dB))
  for cuts (resonances, harshness, sibilance, boom); boosts only from slow.
- Combined g_b = clamp(depth * (w * d_slow + (1-w) * d_fast), -R, +R),
  R = range <= 3 dB, a HARD clamp after summing (never two separate 3 dB).
  w = Tonal/Peaks knob (default 0.5).
- Dead zone 0.5 dB (|d| < 0.5 -> 0) and hysteresis 0.25 dB to stop chatter.
- Gain smoothing per band: attack (gain going down) 5 ms at >= 1 kHz, 20 ms at
  100 Hz, 40 ms below 60 Hz; release 4x attack; Speed knob scales both
  (0.5x-4x). Min time constant >= 2 periods of band centre.
- Silence gate: below -60 LUFS-ish (band energy floor) gains decay to 0.

**Applying the gain.** The 24 band gains are interpolated to a smooth curve
(cubic in log-f) and applied by **linear-phase FFT filtering (overlap-save) of
a 512-tap FIR (256 in Live) rebuilt every hop from that curve** (zero-phase
design, Hann-windowed, so no time aliasing; old/new FIR crossfaded over one
hop). Latency = 256 samples
(FIR) + analysis lookahead.
- Lookahead: Live 0 extra (decides on past audio; reacts within 1 hop +
  attack); High: analysis centred, lookahead N/2 = 1024 samples, so cuts land
  ON the event, not after. Declared latency: Live 256, High 1280 samples at 48k.
- Rejected alternatives (ADR-0333): (a) parametric biquad bank updated per
  block: cheap and zero latency but 24 overlapping bells interact (sum ripple
  >0.5 dB at +/-3), phase shifts per band change with gain (stereo image
  wobble on M/S), and coefficient updates need interpolation that differs with
  block size; (b) direct STFT bin-gain multiply: time-aliasing risk and
  frame artefacts. Biquad bank kept only as a possible eco path if FIR CPU fails.
- Stereo: default linked (one gain curve from max of L/R band powers,
  applied to both: no image shift); option M/S (independent M and S curves,
  S limited to +/-1.5 dB). Mono compatibility: linked linear-phase => L-R
  difference never created.
- RT-safety: everything sized in `prepare()` (FIFOs, FFT plans, FIR buffers,
  band tables); `process()` no alloc/lock/IO/throw/log; denormals flushed
  (`denormals.h`); target JSON parsed off the audio thread and swapped via the
  SDK file-slot mechanism (pre-sized 64-band array, atomic index swap).
- Matched-loudness A/B: bypass path delayed by declared latency; A/B
  compensation gain = running K-weighted loudness difference (`loudness.h`,
  3 s), applied to the louder path only while A/B is held. Bypass with SDK
  crossfade.
- CPU class: **C** (<= 150 us p99.9, <= 300 us max per 128-sample block,
  stereo, ADR-0011 §3.5). Estimate (unverified): one 2048 RealFft + 24-band
  map + one 1024-pt FFT convolution per hop per channel ~ 40-80 us. Eco mode =
  Live quality (1024 analysis, 256-tap FIR). If High exceeds C it is gated off
  until it meets it (CLAUDE.md). No oversampling (linear gain <= 3 dB, no
  nonlinearity): 1x only.

Deliverables: `plugins/native/tonaltrim/{include,src,tests}`, files <= 500
lines each: `analyzer.{h,cpp}` (STFT + bands), `decider.{h,cpp}` (two scales,
clamp, dead zone, smoothing), `fir_applier.{h,cpp}`, `hop_scheduler.h` (FIFO,
fixed grid), `target.{h,cpp}` (JSON shape, normalise, resample), `processor.cpp`,
`descriptor.json`, `quality.json`; target `native_tonaltrim` in
`plugins/native/CMakeLists.txt` (reachable from `sonora_portable`).
Acceptance: §7 tests green with `SONORA_DSP_QUICK=1` < 60 s Release; CPU
measured and in the PR.

## 6. UI  (ui-engineer)

Editor per §2 bound to: curves "applied"/"excess", meters "sat"/"trim_rms",
params of §5, file slot "target" (picker: Neutral, Master Assistant last
report, reference spectrum file, preset). Saturation warning text of §1.4
computed in the UI from curve history (>4 s of 10 s at |g| >= R-0.1).
Button "Open Master Assistant" deep-links the existing panel.
Deliverables: `ui/...` editor files (path per `.claude/context/ui.md`).
Acceptance: editor test renders 24 bars from a fake telemetry; warning shown
on a fake saturated history.

## 7. Tests  (tester)

ctest label `native` (ADR-0007 §7), target `native_tonaltrim_tests`. All synthetic, no hardware:
1. Pink noise stable 30 s, Neutral target: |g_b| < 0.3 dB every band after 3 s.
2. Pink + 2 kHz band burst +8 dB for 30 ms: band gain reaches -3.0 +/-0.1
   (never below -3.0), neighbours |g| < 1 dB, returns to ~0 within 300 ms.
3. Ramp (band tilting slowly 0 -> +6 dB over 20 s): gain follows, clamps at -3.
4. Transient (drum click): no gain move > 1 dB on bands without excess; no pre-ring > -60 dB in Live.
5. Stereo: L-only excess, linked -> identical gains L/R; M/S mode S <= 1.5 dB.
6. Block-size determinism: render 20 s with host blocks 32, 64, 128, 512, 1000,
   random sizes -> **bit-identical** output (memcmp). Same for offline-bounce
   harness vs real-time harness.
7. Stability: no gain oscillation (sign changes per band < 2/s on stable input);
   zipper: spectrum of output on 1 kHz sine while gains move, sidebands < -80 dBc.
8. Neutral transparency: gains forced 0 -> THD+N and IMD (SMPTE) < -110 dB,
   magnitude ripple < 0.05 dB 30 Hz-16 kHz; null vs delayed input < -100 dB.
9. Mono compat: L+R of linked output vs L+R of input differs only by the curve.
10. Hard clamp property: fuzz 200 random signals x params, max|g| <= R.
11. RT: RTSan on process(); no allocation (alloc hook) after prepare.
12. CPU: bench per ADR-0011 §3.5 (p99.9, max) Live and High.
Local-ci contexts: `native`/dsp (paste `tools/local-ci.sh --dry-run` in PR).

## 8. QA  (tester)

Insert on Master of a demo session; play, real-time bounce, offline bounce ->
null test of the two bounces (< -120 dB / identical); toggle Live/High during
stop; load each target source; matched A/B loudness difference < 0.5 LU;
save/reload session restores state; automation of Depth plays back.
Owner listening (dark/harsh/boomy masters, before/after A/B) appended to
`planning/FINAL-ACCEPTANCE.md` by the coordinator.

## 9. Quality checks

RTSan and ASan on the target; rt-safety-auditor (opus) on analyzer, decider,
applier, scheduler; CPU class C measured; files < 500 lines; code-reviewer
focus: determinism (no block-size branches, op order), clamp after sum,
latency report equals real delay (impulse test), state versioning. Docs:
`docs/user/` page for Tonal Trim; ADR-0333 Accepted on merge.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md` (own name, no brands),
CLAUDE.md RT rules, ADR-0011 §2.4/§1.5/§3.5.

## 11. Dependencies and order

No contract PR (§3). One feature, one PR (all slices integrated on
`feat/dsp-master-adaptive-eq`). MVP the owner hears first is slice A+B
on the branch (fixed Neutral target, 24 bands, Peaks+Tonal, Live quality,
generic editor) - tried locally before the full UI lands.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A core: hop scheduler, analyzer, decider, FIR applier, ADR-0333 | dsp-engineer | L | high by owner request 2026-11-21 (DSP/RT core on the Master: every bounce passes it) | opus | feat/tonaltrim-core | origin/main | plugins/native/tonaltrim/src, include, brain/decisions/ADR-0333 |
| B processor, params, descriptor, PDC, A/B, CMake | plugin-engineer | M | med | sonnet | feat/tonaltrim-proc | A | processor.cpp, descriptor.json, CMakeLists |
| C target sources (JSON, MasterReport, reference, preset) | dsp-engineer | M | med | sonnet | feat/tonaltrim-target | A | target.{h,cpp} |
| D tests §7 + CPU bench | tester | M | med | sonnet | feat/tonaltrim-tests | A | tests/ |
| E faceplate spec | visual-designer | S | low | haiku | feat/tonaltrim-design | origin/main | docs/design/tonaltrim.md |
| F editor UI | ui-engineer | M | med | sonnet | feat/tonaltrim-ui | B, E | ui editor |
| G user doc | docs | S | low | haiku | feat/tonaltrim-docs | B | docs/user |

Order: A and E in parallel -> B, C, D in parallel -> F, G -> integrator.
Integrator: plugin-engineer of slice B.
Single PR title: `dsp: Tonal Trim adaptive +/-3 dB master EQ (ADR-0333)`.
Depends on nothing unmerged; reads `MasterReport` (ADR-0318, merged) and the
preset library only through the JSON file slot, so `ai.presets_agent` can land
before or after (until then the Preset source lists factory shapes only).

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| CPU of High (2048 analysis + 512-tap FIR per 2.67 ms) fits class C? Unverified | Measure (researcher, note item 2); if not, High hop = 256 and Live is default |
| Time aliasing/zipper of per-hop FIR swaps audible? Unverified | One-hop crossfade; test 7; fallback hop 256 |
| Default insert point | Last before limiter; doc says so |
| Default target | Neutral pink-tilt -4.5 dB/oct (assumption about "balanced master"; owner may retune) |
| Default params | Depth 50%, Range 3 dB, Speed 1x, Tonal/Peaks 0.5, 30 Hz-16 kHz, Linked, Live |
| "Smart" claim | Adaptive DSP, described as such; learned target (ADR-0334 reserve, `ai.neural_models`) only later, optional |
| Bounce determinism across machines | Bit-identical on same binary/CPU; cross-machine tolerance 1e-6 (FMA differences) |
| Patent overlap (research note) | Generic smoothing/difference only; reviewer checks no specific claim reproduced |

## 13. Done =
- [ ] contract PR merged (N/A: no contract change, §3)
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines

## 14. Amendment 2026-11-22: slice F split (architect)

Slice G (docs) shipped in #1197 (on #1190). F stopped on three blockers, all
re-checked in the code on 2026-11-22 (details and evidence: ADR-0345):
(1) no message sets a file slot from the UI (ADR-0029 "chooser not done");
(2) `processor.cpp` calls no `Telemetry` and declares no `ui_hints()` (the
`descriptor.json` is generated from the param table + `UiHints`, there is no
hand file); the wire itself (curves 2 x 128, 8 meters) is enough;
(3) `PluginLayoutKind` has only `Bands`. This supersedes section 3's "no
protocol change": it holds for the DSP, not for the editor.

Numbers reserved: **ADR-0345** (Proposed, contract), **protocol 113**
(112 went to #1204, ADR-0343, first), **plugin host wire 7** (main 6). Coordinator
confirms at launch (`PRE_PR_ALLOW_PROTOCOL=1`, `PRE_PR_PROTOCOL=113`).

| Slice | Agent | Difficulty | Risk | Tier | Starts from | Content |
|---|---|---|---|---|---|---|
| F1 contract | architect-reviewed `plugin-engineer` | L | high (contracts/) | opus | main | `api/plugin_files.h` (`plugin.file.set`, `InsertInfo.files`), `api/plugin_trim_layout.h` + `BandTrim=2`, `contracts/plugin` `SetFile` verb (host wire 7), fake engine + fake host, conformance + wire tests, ADR-0345, protocol 113 |
| F2 processor telemetry | dsp-engineer | M | med | sonnet | F1 | `ui_hints()` (curves applied/excess, meters in/out/sat/trim_rms/ab_comp, trim layout decl), `Telemetry` publish once per block from the core (no allocation), SDK decl in `ui_hints.h`, generator emits it in `descriptor.json`; test: published values equal core state; RTSan clean |
| F3 host/engine | rt-engineer | L | high (engine/host, concurrency, session files) | opus | F1 | host `SetFile` -> `FileSlots::load` on control thread, engine handler + copy/hash into the session, undo step, `InsertInfo.files` read-back, `descriptor_hints.cpp` parses/validates the trim layout; tests with fake host; a bad path leaves the slot |
| F4 editor | ui-engineer | M | med | sonnet | F1 (fake), F2 | trim faceplate per `docs/design/faceplate-tonaltrim.md` bound to the generated descriptor; Qt file chooser calling `plugin.file.set`; saturation warning from curve history; `ui_*` tests with a fake telemetry; edits the spec and #1197 doc to the real ids (below) |

Delivery (grouped by context, CI blocked until ~2026-11-30, base PRs not
awaited): **PR-1** = F1 alone (contracts; it carries #1190/#1197 commits until
they merge). **PR-2** = F2 + F3 + F4 as one feature branch with sub-branches,
integrator = F3's rt-engineer; one PR because a file slot without the editor
and an editor without the slot are halves. If the owner prefers smaller PRs,
the cut is PR-2a = F2 (native), PR-2b = F3 + F4. Order: F1; then F2 and F3
in parallel (F4 starts against the fake as soon as F1 is on its branch);
then F4 integrates.

Defaults for the open questions (recorded, owner may retune):
| Question | Default |
|---|---|
| Faceplate param ids vs processor ids | Processor ids win: `depth, range, speed, tonal, low, high, stereo, match, target`; the spec's `range_db, balance, low_hz, high_hz, stereo_mode` are edited (F4). A/B = `match` (level-match toggle) plus bypass index 0 |
| `quality` (Live/High) | Not a parameter in v1; Live only. High after the CPU measurement of section 12 (researcher), as a later item |
| Target sources in v1 | Neutral/Warm/Open/File (what the DSP has). Master Assistant / Reference / Preset sources are a follow-up that writes a JSON into the slot via `plugin.file.set` |
| File slot message shape | `plugin.file.set` (insert, slot id, path), empty path = default; error text from the load; one undo step |
| Layout kind | Data kind `BandTrim=2`, never a plug-in id test; generic panel fallback |
| Telemetry points | 24 per curve, as section 3; interpolation to 128 only if the faceplate needs it (then F4 does it in the UI) |
| Meter order | in, out, sat, trim_rms, ab_comp (indexes 0..4; ids as the spec, but `in`/`out` follow ADR-0298 stereo naming) |
| Deep link "Open Master Assistant" | Hidden in v1 if the panel has no deep-link entry on main; not a blocker |
| Hardware/measurement unverified | CPU of High; per-hop FIR swap audibility (section 12): assumptions, researcher measures |

Done = F1 merged first; F2-F4 tests per their rows; `tools/pre-pr.sh` clean.
