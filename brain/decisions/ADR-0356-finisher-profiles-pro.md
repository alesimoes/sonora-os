# ADR-0356: Finisher profiles: level match, true-peak ceiling, bass resolution, compressor role

- Status: Accepted (contract, slice A1; B, the sound, 2026-12-06); sections
  6 and 7 are filled with the measured numbers by the slices that build them
  (C, D)
- Date: 2026-12-06
- Plan: `planning/plans/finisher.profiles_pro.md`
- Amends: ADR-0333 (Tonal Trim adaptive EQ, bands and FFT size), ADR-0345
  (editor contracts), ADR-0318 / ADR-0172 (the Master Assistant keeps the
  loudness targets)
- Protocol, session format: none. Plugin state version of AS Finisher
  and AS Track Finisher: 1 -> 2.

## Summary

An audit found that the Finisher profiles do not behave like a professional
recording chain: the output is quieter or louder than the input, the
ceiling is a sample peak that the EQ's boost can undo, one gain-reduction
meter sums two different things, the bass bands are decided on bins too
wide to see them, and the profiles are too alike. This ADR fixes the
contract the fixes share: two new parameters, `level_match` and
`ceiling_dbtp`, the split of the gain-reduction meter, the removal of the
dead `side` field of track profiles, and the state version that carries old
sessions across unchanged. The sound changes are the later slices'; this
slice changes no processing.

Amended 2026-12-20 (plan finisher.role_rack, sections 11-14): one plug-in
id, two engines. `engine` = Classic | Modern in state version 3; Classic is
the frozen build of 2026-12-20 and every older state opens on it; Modern
gets role profiles, paths, Learn and Glue, and lifts section 9's sub-60 Hz
ban under measured limits. Profile data schema 2. Section 15 (C1):
the status block and the `finisher.status` / `finisher.learn` commands,
protocol 128.
Sections 16-19 append Modern-only stages to state v3 (Loudness; Tone and
Level; Classic seams; section 19: Air, high cut and Notes on the Master,
band Width and high cut on the Track).

## Decision

1. **`level_match`** (toggle, both variants, default on). The Finisher
   compensates the chain's gain so the output keeps the input's loudness
   (BS.1770 short-term, slewed, clamped to +-6 dB; slice B2). It is not the
   existing `match`, which stays: `match` is the A/B control that moves the
   wet level to the dry one for a listening comparison; `level_match` is the
   processor's own running compensation. Appended at the end of each table:
   Master index 17 (after `quality`), Track index 11 (after `profile`). The
   two indices differ because ids are append-only and the Master's indices
   cannot move; formats address a parameter by descriptor order and id.
2. **`ceiling_dbtp`** (dB, Master only, -3..0, default -1.0). The
   true-peak ceiling, the chain's last stage (4x polyphase, BS.1770-4 Annex
   2; slice B3). The existing `guard` and `ceiling` (a sample-peak ceiling,
   -6..0, -0.3) stay until B3 replaces their use, so a saved session keeps
   its sound.
3. **State version 2, old state sounds the same.** Both descriptors move
   to `state_version` 2. `level_match` carries `absent_value` 0: a state
   written before it existed, which does not name it, loads with it off, so
   an old mix is not changed; a new instance has it on (the SDK's
   `ParamInfo::absent_value`, as the Mastering's `latency` did). No
   migration code is needed: the parameters are added, none renamed.
   `ceiling_dbtp` has no `absent_value`: until B3 nothing reads it.
4. **Meter split, within the 8 slots (decided 2026-12-06, architect, owner
   unavailable; recommended default taken).** A telemetry block carries 8
   meters (`kMaxTelemetryMeters`) and the Finisher publishes 8: `gr`, `in`,
   `out`, `balance`, `width`, `open`, `sat`, `trim_rms`. No telemetry
   version 4: the split needs one new slot, not two, and one existing meter
   carries no information the host lacks.
   - Slot 0 `gr` (the fixed gain-reduction slot, ADR-0272, the engine's GR
     history) becomes the **compressor's** gain reduction only (the plan's
     `gr_comp_db`). It is not kept as max(comp, ceiling): no slot is left
     for an alias, meters are live telemetry (no saved session stores
     them), and the only reader of the sum, the tips' `reduction` metric,
     is retuned by B1 against the compressor alone (plan 5.1) anyway.
   - Slot 6 `sat` gives way to **`gr_ceiling`** ("Ceiling GR", dB,
     0..12, the ceiling's limiting; the plan's `gr_ceiling_db`). Readers
     that want the total take the larger of the two.
   - `sat` was misnamed: it is the share of bands pinned at the Range
     limit, not audio saturation, and it is exactly derivable from what is
     already published (the `applied` curve and the `range` parameter).
     The host derives it: the trim panel's line and the tips' `saturation`
     input count `|applied[b]| >= range - 0.05 dB` over the 24 bands, shown
     as "at range N/24". So `TrimLayoutDecl::sat_meter` becomes optional
     (null: derive from the applied curve), a change in the plugin SDK's
     trim layout, `engine/control/src/descriptor_layout.cpp` (no longer
     required) and `ui/qt/src/trim_view.cpp`; Tonal Trim keeps publishing
     its own `sat` unchanged.
   - Kept: `in`, `out` (fixed slots), `balance`, `width` (input
     measurements, tips read them), `open` (from the air detector, not
     derivable from the curves), `trim_rms` (required by the trim layout;
     derivable too, the next to give way if a slot is ever needed).
   - The UI (B5) draws two GR bars side by side, COMP (`gr`) and CEIL
     (`gr_ceiling`), each on its own 0..12 dB scale, never summed.
   Effect: `docs/plugins/finisher.md` "Meters" lists the new set;
   `quality.json` has no meter bar and is untouched by B1 (its
   `guard_over_db` changes with B3's true-peak ceiling).
   Rejected: telemetry version 4 (16 meters): a shared-memory layout change
   for every plugin and the engine, its own contract PR, to carry a value
   the host can compute; it waits for a plugin that really has 9
   independent meters. Rejected: keeping `gr` as the max and dropping `sat`
   and `trim_rms`: both are required by the trim layout, so it costs the
   same layout change twice to keep an alias nobody needs.
5. **`side` of track profiles removed.** A track has one curve for both
   channels and the image is never touched, so the profile's `side` curve was
   read, clamped and never used. It is gone from `profiles_track.json`, and
   the loader accepts and ignores it in a track file (an old file or a
   user's); the master's profiles keep it, required, because the width stage
   steers to it. Per-profile `comp_role` fields arrive with B4.
6. **Loudness is not targeted here.** The Finisher preserves level and
   guards true peak; a LUFS target per profile stays in the limiter and the
   Master Assistant (ADR-0172, ADR-0318).

7. **Two "match" controls, two names.** `match` (A/B, existing) is shown
   as "A/B match"; `level_match` (new) as "Level match". Both descriptors
   currently say "Level match": A1 renames the display name of `match`
   before merge (the id stays, so sessions are unaffected) and B5 labels
   the switches "A/B MATCH" and "LEVEL MATCH".
8. **Modern targets (`finisher.modern_targets`, PR D).** The master
   profiles' spectral slopes move toward a measured modern corpus
   (`brain/research/modern-master-spectral-targets.md`, sections 4 and 6),
   and `tools/gen_master_profiles.py` stops treating a slope fitted on
   linear FFT bins as a log-spaced one (about 0.5 dB/oct of darkness).
   Slopes re pink, dB/oct, 1/6-octave regression: Balanced -2.66 -> -2.00,
   Rock -2.88 -> -2.40, Bright -1.83 -> -1.30, Acoustic -4.11 -> -3.90,
   Warm -3.19 -> -3.20, Electronic -1.48 -> -1.60. Only the slope moves:
   points under 100 Hz, `side`, `tonal`, `air_max_db`, `dynamics` and the
   8-16 kHz contour (the corpus is MP3) stay. Confidence medium for
   Balanced, Rock, Bright, low for the rest; the owner's lossless
   references may re-tune them later.
9. **"Profiles differ" test.** For every pair of master profiles, the
   mean-removed target shapes on the 24-band grid, over the intersection
   of their `band_hz`, differ by rms >= 0.5 dB and max >= 1.0 dB. This
   replaces the plan's 0.75 dB floor: the research gives a reason for 0.5
   (half a corpus band's standard error, about 0.3 dB/oct of slope), the
   0.75 had none, and with the new targets the closest pair sits at 0.75
   rms, so a 0.75 floor would have zero margin. It is an engineering
   threshold, not a perceptual one; no slope order is asserted.

10. **Compressor role: glue (slice B4).** The Finisher's compressor is a
    programme-relative glue compressor, not a peak catcher: its detector
    runs through a 2nd-order 80 Hz high-pass (a note of bass that the ear
    hears as steady does not pump the programme), and it holds its state
    under -60 dBFS (a mean power of 1e-6; it was -90) where a noise floor
    would be learnt as programme. It has no make-up gain of its own: the
    loudness it takes is given back by the level match, once (decision 1),
    never twice. The per-profile `comp_role` field of the plan is not added:
    every profile uses the glue role, and the profiles' own ratio, threshold,
    timing and `max_gr_db` already differ; a second role would be a field
    nothing reads (the same fault decision 5 removes from `side`).
11. **Level match without touching the decider (slice B2).** The plan asked
    for both an energy-weighted mean in Tonal Trim's decider and the
    compensation after the chain. Only the compensation is built: the
    decider is shared with Tonal Trim, its mean is the shape-not-level
    definition of ADR-0333 section 3, and changing it moves Tonal Trim's
    sound and goldens in a PR whose subject is the Finisher (and PR C
    regenerates those goldens). The compensation alone meets the bar
    (section 4), so the weighting is not needed; it is a candidate for the
    Tonal Trim PR if its own measurement asks for it.
12. **The ceiling reuses `dsp::LookaheadLimiter` (slice B3).** The true-peak
    ceiling is the common library's look-ahead limiter in its 4x
    true-peak mode (section 5), not a second implementation: one detector,
    one set of measurements (`common/dsp/tests/test_limiter.cpp`). The old
    sample-peak `ceiling` parameter stays in the table (ids are append-only,
    a saved state names it) but nothing reads it and the editor does not
    show it; `guard` still switches the stage.

13. **Owner correction: brighter master slopes, File without a file is the
    profile (2026-12-08).** The owner heard the corpus-mean targets as too
    much bass on his own mix, and darker with a profile than with Target on
    File and an empty slot. Two changes. (a) Every master slope moves
    1.0 dB/octave brighter (Balanced -1.00, Rock -1.40, Bright -0.30,
    Acoustic -2.90, Warm -2.20, Electronic -0.60 re pink). The basis is the
    owner's listening on his own mix, not a new reading of the corpus: the
    decision 8 slopes were corpus figures moved toward -9 LUFS and shrunk
    toward the old values, and the corpus cannot pin a slope within
    0.5-1 dB/octave (research note sections 4 and 6), so a 1.0 dB/octave
    move stays inside what it allows. One shift for all keeps decision 9's
    distances and the genre order. The low points
    under 100 Hz, `side`, `tonal`, `air_max_db` and `dynamics` do not move;
    the track profiles are hand-set shapes, not corpus slopes, and do not
    move. No convention error was found: the profiles, the corpus and the
    analyser all use band power over a 1/f reference (pink reads flat). (b)
    Target on File with no file loaded steered to the slot's neutral pink
    shape, so a session left on File sounded unlike its profile; it now
    uses the profile's curve, fresh or switched live
    (`test_native_finisher_target_file`). Section 8 has the figures.

## Consequences

- A new instance has `level_match` on and `ceiling_dbtp` -1.0, so its
  sound differs from before B (louder or quieter by the chain's own gain,
  now compensated; the ceiling true-peak): the golden renders were
  regenerated by B, with the before and after in the PR. An old saved state
  has `level_match` off (decision 3), and its sound moves only by the glue
  detector (decision 10, which changes when the compressor acts, at most
  3 dB on a programme that was already compressed) and by the ceiling's
  change from sample-peak -0.3 to true-peak -1.0 (a state does not name
  `ceiling_dbtp`, so it takes the default); "the same sound" holds for the
  spectral stages, which B does not touch.
- The latency is 24 samples longer than before B (the 4x detector's delay;
  736 at 48 kHz in Live), reported to the host exactly as before.
- Plugin hosts that stored automation by descriptor index keep working for
  every parameter that existed: the new ones are at the end.

## 4. Level match, measured (slice B2)

`finisher/src/loudness_match.cpp`. Two K-weighted (`dsp::k_weighting`,
BS.1770-4 Annex 1) short-term loudness estimates, 3 s of 128-sample blocks,
of the chain's input (delayed by the core's latency, so a chain that does
nothing reads exactly 0 dB) and of its output; the gain is their difference,
held under -60 LUFS, slewed at 1 dB per second on a 64-sample grid, clamped
to +-6 dB, applied before the A/B match and the ceiling. Open loop: the
output measured is the chain's, before this gain. 128-sample blocks (not
BS.1770's 10 ms, 480 samples) so that a host's silent preroll that keeps the
core's hop grid keeps this one too: with 480 the format drivers' "second
instance from saved state" scenario differed by 2e-5 dB.

Measured by `sonora-dsp-measure --processor finisher` (and `finisher_track`)
with `SONORA_DSP_QUICK=1`, 48 kHz, 12 s of noise, BS.1770 integrated
loudness (`dsp::LoudnessMeter`) of output against input, level match on
(default), bar `level_match_lu` 0.5 LU. Pink noise at -20 dBFS RMS, the
whole run: Finisher defaults 0.053 to 0.063 LU over the six profiles (golden
settings: 0.068 to 0.078), with level match off -0.63 to -0.99 LU; Finisher
Track defaults 0.001 to 0.017 LU over the seven (golden settings up to
0.013), off -0.02 to +0.59 LU. White noise (far from every target, the
chain loses 3.8 to 4.5 dB), second half of the run: 0.001 to 0.002 LU
(Finisher), up to 0.005 (Track). The whole-run figure on white noise is
0.52 to 0.62 LU: the gain is slewed on purpose, so it spends the first
seconds on its way, and a 12 s run is short next to a 4 dB correction at
1 dB per second; the steady state is what the bar holds. The gain computer
alone (`test_native_finisher_level`): identity bit for bit, +-3 dB followed
to 0.001 dB, +-10 dB stopped at the +-6 dB clamp, steepest 1.001 dB/s,
block-size independent, calibrated to BS.1770 (-19.99 LUFS for a stereo
pair of -20 dBFS sines, 0.01 dB off the definition's -20.00).

## 5. True-peak ceiling and latency, measured (slice B3)

`finisher/src/ceiling.cpp` wraps `dsp::LookaheadLimiter` (look-ahead 72
samples = 1.5 ms at 48 kHz, 100 ms release, linked channels, true-peak mode,
the 4x detector at 48 taps per phase, 24 samples of delay), after the level
match and the A/B match: the chain's last stage. Reported latency, exact and
measured equal to it by the harness in every configuration (Live and High at
44.1, 48 and 96 kHz): Live 730, 736, 1448; High 1370, 1376, 2728 samples
(Live at 48 kHz was 712; High 1352). `guard` off keeps the delay.

Output true peak against `ceiling_dbtp` by the harness's 16x reference
meter (`dsp::reference_true_peak`, which shares no code with the 4x
detector), bar `guard_over_db` 0.1 dB: an fs/4 sine at 45 degrees (0 dBTP,
-3 dBFS samples) at ceilings -1 and -3 dBTP: +0.038 dB; hot white noise
band-limited at 20 kHz with every lift engaged: -0.041 dB. Limit: content
up to Nyquist (unfiltered white noise) reads +0.674 dB over on that
reference, the figure `limiter.h` records for the 4x detector; the removal
of it is `dsp::TruePeakGuard`, an 8x stage costing several times the whole
Finisher, so it is not built here (the ceiling is a safety net; a limiter
before the Finisher is the mastering stage, ADR-0011 3.2). That case is
printed by the harness, not held. The processor test measures a clipped,
lifted programme at -1 and -3 dBTP: -0.990 and -2.990 dBTP, gain reduction
meter 2.97 and 4.89 dB.

CPU, the harness's code path (`--cpu --cpu-seconds 20`, per-block minimum
of 5 renders, 128-sample blocks, 48 kHz stereo, native GCC Release, 16
cores, load average 1.4 to 2.4, not a bare-metal RT run), 2026-12-06:
Finisher Live p50 97.9, p99.9 226.4, max 227.0 us; High p50 99.4, p99.9
183.7, max 184.8 us; Finisher Track p50 20.3, p99.9 43.4, max 43.5 us.
Inside class D's 400 / 800 us and the Track's 150 / 300 us bars; the
1024-tap Master FIR (main, before B) and B's two stages are in the figure
(2026-11-29: Live p50 45.3, p99.9 71.3 us, before the FIR).
## 6. Bass resolution; the Live limit (filled by PR C)
## 7. Profile distinction, measured (filled by PR D)

Slice D1 to D3, measured on 2026-12-07 (Linux x86-64, GCC Release,
`SONORA_DSP_QUICK=1`, 48 kHz, Live quality; the machine was shared, so the
suite times are upper bounds).

**Slopes (D3, decision 8).** `tools/gen_master_profiles.py` now takes the
slope per profile as the number it regresses to on 1/6-octave points (100 Hz
to 10 kHz, re pink), not Pestana's Table 2 figure: the old points regressed
to the published number, but that number came from a regression on linear
FFT bins, which weights the top octaves and reads about 0.5 dB/octave too
dark when it is applied to log-spaced points. New slopes: Balanced -2.00
(was -2.66), Rock -2.40 (-2.88), Bright -1.30 (-1.83), Acoustic -3.90
(-4.11), Warm -3.20 (-3.19), Electronic -1.60 (-1.48). The regenerated
points equal the research note's table (section 6) to 0.1 dB (its own
rounding) and a second run of the tool writes the same bytes. On the
Finisher's 24 band centres (ERB spaced, denser at the top) the same
targets regress 0.11 dB/octave steeper than on 1/6-octave points; the
validation test says so and accepts 0.15. Confidence: medium for Balanced,
Rock and Bright, low for the rest; each profile's `source` says so. What
did not move: points under 100 Hz (until D1), the 8-16 kHz contour shape,
`tonal`, `air_max_db`. The owner's lossless reference tracks would
re-tune these: the corpus is MP3 and quieter than commercial masters.

**Differentiation (D1).** The audit's three families were Balanced, Rock and
Warm (ratio 1.4-1.6, the same low end, nearly the same width), Bright and
Electronic, and Acoustic alone; at the default Dynamics 30 % the effective
ratio was 1.09 to 1.18, which no listener separates. Without touching a
slope, in `gen_master_profiles.py` (OURS: our own numbers, no source):

| profile | ratio at 100 % (effective at 30 %) | low points 40/60/80 Hz (re 100 Hz) | Side re Mid at 1 / 4 / 12 kHz |
|---|---|---|---|
| Balanced | 1.5 -> 2.0 (1.15 -> 1.30) | -14/-5/-1 (same) | -12/-10/-9 (same) |
| Warm | 1.4 -> 1.6 (1.12 -> 1.18) | -12/-4/-1 -> -10/-2/+0.5 | -13/-12/-11 -> -14/-13/-12 |
| Bright | 1.5 -> 2.2 (1.15 -> 1.36) | -14/-5/-1 -> -16/-7/-2 | -11/-9/-8 -> -9/-7/-6 |
| Acoustic | 1.3 (1.09) same | -12/-7/-2 (same) | -11/-10/-9 -> -12/-11/-10 |
| Electronic | 1.6 -> 2.6 (1.18 -> 1.48) | -6/-2/+0.5 (same) | -10/-8/-7 -> -8/-6/-5 |
| Rock | 1.6 -> 3.0 (1.18 -> 1.60) | -14/-5/-1 -> -12/-3/0 | -10/-9/-9 -> -11/-9/-9 |

The thresholds, attack and release times, `max_gr_db` (the ceiling of the
gain reduction, hence the tips' thresholds) and the band limits did not
change. The Track set: Keys and Strings were the closest pair (0.54 dB rms,
ratio 1.6 against 1.3 at 100 %); Keys gets presence (+0.5 dB at 3 kHz
instead of -1) and ratio 2.0, Strings a duller top (-13 dB at 14 kHz) and
a fuller 300 Hz; the pair is now 1.55 dB rms, 2.47 dB max and 0.21 apart in
effective ratio.

**Distance (D2, decision 9).** Mean-removed target shapes, intersection of
the band limits, `test_native_finisher_profile_distinction`:

| | smallest rms / smallest max over the pairs (dB) | pairs under the bar |
|---|---|---|
| Master before | 0.47 (Balanced-Rock) / 0.90 | 1 (Balanced-Rock); 3 under 0.7 rms |
| Master after D3 only | 0.76 (Bright-Electronic) / 1.50 | 0 |
| Master after D3 and D1 | 0.78 (Balanced-Electronic) / 1.50 | 0 |
| Track before | 0.54 (Keys-Strings) / 2.18 | 0 (Keys-Strings 0.04 over) |
| Track after | 1.19 (Guitar acoustic-Keys) / 2.47 | 0 |

Bars 0.5 rms and 1.0 max. D1 moves the Balanced-Rock pair from 0.86 to
0.95 rms (1.63 to 2.54 max) and Bright-Electronic from 0.76 to 0.90; the
closest pair is Balanced-Electronic, 0.78 against a bar of 0.5, because the
two slopes (-2.00, -1.60) are the corpus's and the research note says the
corpus cannot pin them within 0.5-1 dB/octave: that pair is told apart by
its ratio, width and low end as well (rendered table below). A copy of
Balanced tilted 0.15 dB/octave reads 0.32 rms and 0.66 max, under both
bars, so the gate can fail.

Rendered (pink noise and a narrow, bass-heavy, muffled synthetic mix,
default settings, through the core): every pair differs by at least one of
the applied Mid curve (rms >= 0.25 dB), the effective ratio (0.2) or the
output Side-over-Mid level (0.5 dB). Master, closest on the curve: Bright-
Electronic 0.43 dB (and 0.71 dB of width), Balanced-Electronic 0.46 dB
(ratio 0.18, width 0.34: the curve carries it), Balanced-Rock 0.46 dB
(ratio 0.30). The suite also renders every factory profile (13) on its own
contour and on the contour 1 dB/octave darker (Depth 100 %, Range 6 dB) and
holds the applied curve's slope to the tonal weight times the tilt
(`test_native_finisher_profile_slopes`): within 0.15 dB/octave for the six
master profiles, half of the closest pair of master slopes (measured 0.03
to 0.09 off, own contour left alone to 0.10 dB/octave and 0.10 dB mean
gain), and within 0.25 for the seven track profiles (measured 0.01 to 0.19
off: the decider's 0.5 dB dead zone flattens the middle of a tilt on
profiles that span fewer octaves; they have no slope target to confuse).
The FIR's realised magnitude agrees with the output's own band gain at
250 Hz and 4 kHz to 0.06-0.46 dB (bar 0.75). The level in and out of every
profile through the processor is the harness suite's (`loudness_in_out`,
all six master and seven track profiles, unchanged bar 0.5 LU).

## 8. Owner correction, measured (2026-12-08)

Linux x86-64, GCC Release, 48 kHz, Live quality. The owner's mix (a 40 s
range, private audio, not in the tree) bounced offline with the Finisher and
the Limiter bypassed is the Finisher's input; the Finisher then ran at the
session's values (Amount 41 %, Range 3.5 dB, Dynamics 100 %). Low minus mid
is the mean band level re pink at 81-215 Hz minus 863-1336 Hz, mean-removed
shapes, first 5 s ignored.

| | low minus mid (dB) |
|---|---|
| Finisher input | 2.4 |
| Rock, before (Target on Profile) | 3.6 (+1.2 over the input) |
| File, empty slot, before (neutral pink) | 1.9 |
| Rock, after (Profile, or File with no file) | 2.8 (+0.4) |
| Balanced, after | 2.4 (0.0) |
| Bright, after, Amount 41 % / 100 % with Range 6 dB | 1.7 / 0.8 |

Target change re 100 Hz at 1 kHz: every master profile 3.3 dB less low end
against the mids (Balanced -5.8 -> -2.5 dB, Rock -7.1 -> -3.8, Warm -9.8 ->
-6.4, Bright -3.5 -> -0.1, Acoustic -12.1 -> -8.8, Electronic -4.5 ->
-1.1), and about 5.3 dB at 4 kHz. The golden renders were regenerated (the
default is Balanced, whose curve changed); the PR lists the suites that ran
and the ones that did not.

## 9. No boost under 60 Hz (owner, 2026-12-08)

Owner: the Finisher "is adding frequencies that should be low by default,
like 20 Hz, 30 Hz, up to about 60 Hz". Decision: **no boost at all under
60 Hz**, in any profile, setting, target (Profile or a loaded File) and
variant (Master and Track), on the Mid and on the Side; the allowed boost
rises gently from 0 dB at 60 Hz to the Range at 100 Hz (the square of the
log-frequency position times the Range: +2.1 dB at 81 Hz with Range 6).
Cuts pass everywhere. Parameter and plugin ids, the state version and the
data files are unchanged.

Causes, in the order they mattered:
1. the 81 Hz band (in range for every profile; Electronic also keeps the
   30 Hz one) was boosted by up to the Range whenever the mix had less low
   end than the target, and the monotone curve between the 30 Hz point and
   it put about half of that at 50 Hz;
2. the window-method FIR (1024 taps on the Master, 256 on the Track)
   smooths the asked curve by its window's main lobe, four bins wide (190
   and 750 Hz), so a boost at 81-215 Hz reached DC however the bands were
   clamped. Clamping bands alone cannot keep the realised response under
   0 dB down there.

Fix: the core clamps every band's boost to the ceiling above
(`low_boost_ceiling_db`, config.h), and the FIR applier gets an optional
low guard (`FirApplier::limit_low_boost`, Tonal Trim's own designs are
unchanged). The design is linear in the grid's linear gains, so the
realised response at check points every 10 Hz from DC to 60 Hz is a fixed
linear map of them, computed once when the guard is armed (not on the
audio thread). Per curve the guard evaluates the map, solves in closed
form the largest common scale of the grid points at or under 60 Hz that
holds every check at 0 dB (never under the curve's own -limit, so the
Range ceiling holds) and designs once: the same number of FIR designs per
curve as before the guard. When the floor cannot hold it, the positive
bands that can leak under 60 Hz are dropped and the solve repeats; the last
round drops every boost, whose response the window keeps within its
ripple (~0.0004 dB) of 0 dB. Every outcome, the last round included, is
checked against 0.01 dB with the same exact map, and the test drives each
round (curves boosted to +8 dB above 60 Hz, everywhere, and alternating).
A first version iterated up to 144 designs per curve on the audio thread;
review of PR #1269 refused it.

Trade-offs, measured and accepted:
- the guard holds 0 dB by cutting the lowest grid points, so a curve that
  boosts 80-200 Hz now comes with a cut under 60 Hz (Warm and Acoustic at
  Amount 100 / Range 6 on the owner's mix: -1.5 to -1.9 dB at 20 Hz, about
  -0.1 dB at 60 Hz). Cuts are allowed by the owner's rule;
- the bands are clamped to (u^2 x Range) between 60 and 100 Hz, u the
  log-frequency position, but the FIR spreads the 81 Hz band's boost down
  to 70 Hz, so the realised envelope the test holds is (u x Range): +1.8 dB
  at 70 Hz and +3.5 dB at 80 Hz with Range 6, measured at most +0.9 and
  +1.7.

Level match (decision 1) stays a broadband loudness gain: it moves 20 Hz
with every other frequency and is not a sub boost; the test measures the
core, before it.

Measured (`test_native_finisher_sub_guard`, Linux x86-64, GCC Release,
48 kHz, Live): see the table the PR carries for the before and after
gains at 20/30/40/60/80 Hz on the owner's mix (private, not in the tree)
and on pink and bass-light synthetic signals.

## 10. Low Cut, on by default (owner, 2026-12-08)

Owner: "the Finisher should have this cut in it, a button that turns on
low cut and selects the frequency where the cut starts". Both variants get
two parameters, appended after every existing one (ids, order, UIDs and the
state version unchanged): `low_cut` (toggle, default **on**) and
`low_cut_hz` (20-120 Hz, log taper, default 30 Hz). They have no
`absent_value`: a session saved before them opens with the cut on at
30 Hz, because the owner wants it by default in every mix.

The block (`finisher/low_cut.h`) is a 4th-order (24 dB/octave) Butterworth
high-pass at the processor's input, before the corrector (which then never
learns from or corrects what is removed) and before the level match's dry
(the cut is a choice, not a loss to make up). Two trapezoidal SVF sections
(Zavalishin 2012) from `design_matched`; the coefficients ramp per sample
over each block towards the smoothed frequency, and the switch crossfades
filtered and unfiltered over 20 ms with the filter always running, so
neither a sweep nor a toggle clicks. Minimum phase: no latency, reported
latency unchanged. On the faceplates the switch and the frequency sit next
to the balance controls (Master) and after the limits (Track).
`test_native_finisher_low_cut` holds the response (-3.01 dB at the corner,
<= -23 dB an octave under it, flat three octaves above, at 20-120 Hz and
44.1/48/96 kHz), the identity when off and the no-click bar.

## 11. Classic and Modern engines; role profiles and paths (owner, 2026-12-20)

Owner: keep the current mix ("classic e modern versão dos plugins"). Both
Finishers get one parameter appended after every existing one: `engine`
(choice Classic | Modern, not automatable, not reconfiguring), and
`state_version` goes 2 -> **3**. Ids, URIs, UIDs and every earlier
parameter index are unchanged.

- `engine` defaults to **Classic** (`def` 0 and `absent_value` 0). A
  session stores insert values as port keys (`model::ParamValue`) and a key
  it lacks stays at the port default, so only a Classic default keeps an
  old session, a paste, a preset or an undo of an old value list on the
  sound it was mixed with; a state with no `engine` (v1, v2) opens Classic
  too. Modern is chosen explicitly. Follow-up (S1): new inserts are created
  with `engine` = Modern written explicitly by the insert-creation path;
  until the Modern stages exist that changes no sound.
- A v2 state saved again is written as v3 with `engine` = classic; it
  loads and renders bit-identical to the v2 state
  (`test_native_finisher_classic_state`, `_engine`).
- A version-2 build (before this) refuses a v3 state with "state version 3
  is newer than this processor's 2" (the SDK rule): a session saved after
  the change does not open half-read on an old build; the operator sees
  the refusal.
- Classic is frozen: `src/classic`, `include/sonora/finisher/classic`,
  `data/classic` (copy), security and crash fixes only, and the
  behaviour-neutral seams of section 18. Modern reads its
  own seed, `data/profiles_*.json`, compiled into its own byte arrays.
- Until the Modern stages ship, Modern runs the same core over the seed,
  which equals the Classic copy: Modern renders bit-identical to Classic.
  `test_native_finisher_engine`'s placeholder-equivalence check holds that
  and fails on purpose the day the seed or a stage differs; it is then
  replaced by the Modern tests, never loosened.
- A switch while playing glides like a profile change, even when set at
  once (not a jump).
- A switch is one parameter value, so its undo is one step (the states
  either side differ in `engine` alone). The undo entry itself is the
  editor's (UI slice S5); a switch is never automatic.
- Role profiles and parallel paths (Modern only): stages are built from
  the existing native kernels by an injected `PathFactory`
  (`include/sonora/finisher/path_factory.h`; a stage's `kind` is a native
  plug-in id), at `prepare()`, fixed maxima (6 paths x 6 stages), summed
  with smoothed levels, delayed to the longest path; reported latency =
  max. Defined by slice S1; nothing runs them yet.

### 11.1 Section 9 amended for Modern only

Classic keeps section 9 unchanged. Modern may boost under 60 Hz (owner:
"os boosts abaixo de 60hz continuam, nada fica fora") under measured
limits, checked by the schema-2 validator, not a ban:
1. a boost under 60 Hz requires the stage's high-pass (`hpf_hz`) at or
   below half its frequency;
2. the boosts under 60 Hz of a profile sum to at most `low_boost_max_db`
   (default: the largest hand-made value + 1 dB), counted inside the level
   match so the output loudness does not move;
3. the true-peak ceiling stays last; 4. a test per role asserts 1-3 (S2).
Until the Modern stages ship the core's section 9 guard still runs in both
engines, so nothing under 60 Hz is boosted yet.

### 11.2 Profile data schema 2

Schema 1 plus, per profile, an optional `version` and a `modern` block
(`include/sonora/finisher/modern/profile_schema2.h`): `low_boost_max_db`,
`hpf_hz`, `cut[] {lo_hz, hi_hz}` (bands the profile stores as filter
corners, never gains) and `taste[]` (at most 12; `kind` bell | notch |
low_shelf | high_shelf, `hz`, `gain_db`, `q`, `origin` generic | recording,
optional automation `lane`). Rules: no gain above 0 dB inside a `cut`
band (target points or taste), the sub rules of 11.1, finite values,
`q` > 0. `generic` entries always apply; `recording` ones are re-measured
by Learn on another song. The `paths`, `macros`, `reference`,
`level_re_mix_db`, `room_send_db`, `eco` and `provenance` fields of the
plan arrive with S1/S2 (`paths` and `cpu` in 11.4). Schema-1 files stay valid. Classic's data copy is
never schema 2.

### 11.3 Path phase: minimum phase, and the guitar sub's band (S2, amendment)

Decision (dsp-engineer, 2026-12-20): the multiband stages of `bass_sub`
and `guitar_presence` stay **minimum phase**, not the session's linear
phase. A linear-phase crossover costs 1024 samples at 48 kHz, four times the
Track Finisher's whole latency (256), and a path may not exceed the base's
latency without moving Classic's (path_runner.h); the alternative, delaying
the base, changes the reported latency in both engines. The price is that a
path's own filters rotate its phase against the dry signal, so the sum is
**measured, not assumed**: `test_native_finisher_path_kinds` sums each
essential path with the base at 0 dB path level (the worst case: the hand
levels are 0 to -8 dB) and requires no notch deeper than 3 dB at 200-400 Hz,
and 6 dB at 50-150 Hz at the mixed level. Measured 2026-12-20 (48 kHz, stereo, i7-11800H; worst tone of
200/250/300/350/400 Hz at 0 dB path level, dB re the base): voice smash
+1.5, bass sub +0.2, guitar sub -0.3, guitar punch +3.8, bass grit -1.1.
Before S2 the grit's session high-pass (12 dB/oct at 400 Hz) summed to
-3.9 dB at 200 Hz (S1 had seen -3.9 at 150-200 Hz): it is now 48 dB/oct, so
its 200-300 Hz leakage no longer cancels the dry bass. Bass sub at its mixed
level still sums to -2.3 dB at 100 Hz and -1.7 dB at 150 Hz (inside the 6 dB
bar; its multiband's own phase), printed by the test, not hidden.

The `guitar_sub` finding (owner, 2026-12-20, brain/research/2026-12-20-gtr-
sub-delay.md): in the hand mix the Gtr Sub bus carried 150-800 Hz through a
minimum-phase EQ (group delay 186 samples at 100 Hz falling to 21 at 420 Hz),
which cancelled part of the dry guitar (-1.0 to -1.4 dB at 300-420 Hz, 2-5 dB
of extra mono loss at 159-317 Hz). The Modern kind is band-limited to
20-150 Hz **by construction**: two cascaded Linkwitz-Riley 4th-order
low-passes (the multiband kernel's band 1 soloed, crossover 130 Hz; 48 dB/oct),
after the saturator so its harmonics land in the stop band; the hand EQ's
narrow 364/527/589 Hz moves are the profile's taste layer. Tests: the path
alone is at least 30 dB under its 80 Hz level from 400 Hz up, and the sum with
the dry path has no notch deeper than 1 dB across 200-420 Hz at 0 dB path
level. Measured: the path alone is -77 dB at 400 Hz and under -105 dB from
600 Hz, re its 80 Hz level; the sum with the dry guitar is -0.32 dB at 200 Hz
and within 0.1 dB from 220 to 420 Hz (the hand mix: -1.0 to -1.4 dB at
300-420 Hz).

### 11.4 Role profiles, the `role` and `paths_on` parameters, the CPU gate (S2)

Role profiles are Modern's: `data/profiles_track.json` (schema 2) holds the
seven generic profiles, then the roles, each with `version`, `modern`
(11.2), `paths` (catalogue kinds, optional `level_db`) and `cpu`. The
Classic parser stays frozen and strict: the Modern reader
(`role_profiles.h`) strips those keys from a copy before it reads the base
fields, so `data/classic` can never carry them. Two parameters are appended
to the Track (still state version 3, `absent_value` 0): `role` (choice None +
the roles in the file's order; the shared `profile` choice is left alone,
because Classic's golden render iterates it) and `paths_on` (toggle, default
on; absent = off, as the macros). Classic ignores both.

CPU gate (ADR-0011 section 3.5; class C, p99.9 <= 150 us with the Track
Finisher under it, `bench_native_finisher_paths`, S1's figures): `on` =
vocal lead 70 us, vocal backs 70, snare 111, drum bus 95; `eco` = bass (181
as mixed, 115 eco): its paths are built eco (Saturator for the Neural Tube)
and nothing costlier is reachable; `gated` = guitar base (173 us, over even
in eco): its paths are not built until a cheaper variant meets the class.
The gate lives in the Modern seed (`resolve_paths`): Classic never reads the
seed, and `test_native_finisher_roles` proves a Classic render is bit-identical
with any `role`, `paths_on` and macro values, and that a gated role renders
the same with `paths_on` on or off. Kick and guitar riff have no paths: the
catalogue has no kind for the kick punch or the guitar bus body/presence
sends yet (follow-up).

Not done in S2 (data only): the tonal stage does not apply `hpf_hz`, the
taste bank or the 44 Hz sub bell yet; until it does the core's section 9
guard still runs in both engines, so the data is validated and carried but
not heard. The `reference` measurement, Learn and the stereo balance stage
arrive with S3 and S8.

### 11.5 The Modern tonal stage applies the role (S2b)

Decision (dsp-engineer, 2026-12-21; plan finisher.role_rack S2b). The
paragraph "Not done in S2" above is closed by this section.
- **Where**: on the Finisher core's output, before the parallel paths are
  summed and before the level match, so the level match counts its boosts
  (11.1 rail 2). Track only, Modern only, and only with a `role`: Classic,
  the Master and Modern with role None leave the bank idle, and an idle bank
  does not touch the signal (Classic golden, `_engine`'s equivalence and the
  S1 Modern render hold bit-identical).
- **What**: a fixed bank of 13 sections (`modern/tonal_profile.h`,
  `taste_layer.h`): slot 0 the HPF `hpf_hz` (second-order Butterworth,
  12 dB/oct: the schema has no slope, and the hand HPFs folded into the
  roles were 12 dB/oct or gentler), slots 1-12 the taste entries in file
  order (bell and notch as cookbook bells with their gain and Q, shelves as
  cookbook shelves), each a matched design (Vicanek 2016) run on the
  trapezoidal SVF. Zero latency: the reported figure is unchanged.
- **Recording entries**: off unless the new Track parameter `learn_taste`
  (toggle, appended after `paths_on`, default and `absent_value` 0, not
  automatable, still state version 3) is on. Learn writes it (section 13);
  a session saved with it on restores it. One switch for the whole layer;
  per-entry acceptance is a follow-up of Learn.
- **Rails, again at design time** (a rail only the loader checks is one
  bad file away): a boost centred under 60 Hz without an HPF at or below
  half its frequency is dropped; the centred sub boosts are scaled to
  `low_boost_max_db`; a boost centred in a `cut` band is dropped. The
  true-peak ceiling stays last (Master). The core's section 9 guard still
  limits the core's own spectral target in both engines; the 44 Hz bell is
  the tonal stage's, behind its HPF.
- **Change**: every design is turned into coefficients in `prepare()` (control
  thread); a role, `learn_taste` or engine change ramps each section's SVF
  coefficients over 20 ms per sample (a section that appears or leaves keeps
  its poles and ramps only its output mix: a crossfade with the input). A
  change asked mid-ramp waits for its end. No allocation, lock or log in
  `process()`.
- **Data**: `role_bass`'s 226 Hz +6 dB Q7 bell is `recording` (C3 rule:
  Q >= 4 with |gain| >= 4 dB, the rule `tools/session-to-profile.py`
  applies), not `generic`. Profile version unchanged: no session heard the
  taste layer before this stage existed.
- **Measured** (`test_native_finisher_modern_tonal_response`, periodic pink
  noise, 1/3-octave bands, 48 kHz): every role, with and without the
  recording entries, within +-0.5 dB of the analog curve of its sections
  from 40 Hz to 16 kHz and +-1 dB outside; no cut band shows a boost.
  `_switch`: role and recording-entry changes under a 200 Hz tone depart
  from the 20 ms crossfade reference by less than -60 dBFS above 2 kHz,
  where the same change without the ramp is over that bar. The figures and
  the CPU bench are in the PR that carries this section.
- **CPU gate re-measured at q128** (ADR-0011 section 4: p99.9 at 128
  frames, 48 kHz, stereo; it wins over the plan's first "64 frames").
  `bench_native_finisher_paths --roles 128`: the Track Finisher in Modern
  with the role, recording entries on, plus the role's paths; 1000 warm-up
  then 10000 blocks, Release, i7-11800H, load 0.83 before and 0.87 after (a
  run ending at 1.06 was discarded); p99.9 in us, as mixed / eco: vocal lead
  69.7 / 80.6, vocal backs 68.3 / 68.9, bass 179.3 / 123.7, guitar base
  296.4 / 292.8, snare 120.0 / 117.2, kick 55.6, drum bus 93.0, guitar riff
  55.8. So bass is `eco` (the cheapest variant that fits) and guitar base
  stays `gated` (over even in eco); the rest are `on`. The data records
  these as `bench_us` / `eco_us` and the 64-frame run (informative,
  `q64_us` / `q64_eco_us`; bass 120.2 / 80.7, guitar base 187.9 / 138.1).
  11.4's figures are superseded.
- **Cut-band rail, measured**: rail 3 also measures the whole design across
  each `cut` band (log grid, edges included) and scales the boosts that lift
  it until it is at most 0 dB. On the shipped data it trims the drum bus's
  99 Hz low shelf, which lifted the 28 Hz edge of its 20-28 Hz band by about
  0.25 dB over its 30 Hz HPF.
- **Target curve**: the profile's schema-1 `spectrum` is the core's
  spectral target for the whole programme (what the adaptive corrector
  steers toward), not an EQ curve for this stage, so the stage's response is
  held to the analog curve of its own sections; a role "tonal curve" to
  compare against does not exist in the data (follow-up if wanted).
- **Not gated**: rail 2 counts boosts *centred* under 60 Hz, as 11.1 and
  the validator do; a shelf or bell above 60 Hz spills below it (drum bus
  low shelf 99 Hz, guitar riff 98 Hz bell). The test prints the largest band
  under 60 Hz per role; whether rail 2 should be measured is a follow-up.

## 12. Glue on Master (Modern)

Reserved for slice S4: one optional stage, the existing bus-compressor
kernel at 60 % mix plus the existing tape kernel, off by default, on in a
new master profile `dense`; the true-peak ceiling stays last.

## 13. Learn (Modern)

Reserved for slice S3: `learn.h`, a pure `resolve(profile, report)` on the
layer-1 measurement report; results reach the audio thread as a
preallocated parameter set behind an atomic index. Deferred from S0
because it depends on the measurement report contract (PR #1331).

## 14. Measurement report and agent tools

The layer-1 report and the SSP agent tools (`render.subset`,
`render.solo`, `measure.file`, `measure.stem`, `measure.compare`,
`role.profile`, `finisher.apply`) are slice S0b's contract (PR #1331), not
this one; schema 2's validator does not read them.

## 15. Status block and the Learn command (plan finisher.role_rack C1, protocol 128)

- **Status block** (`plugins/native/finisher/include/sonora/finisher/modern/status.h`):
  per path {id, peak and RMS dB, eco, gated off, latency in samples}, the
  total latency, the role and the Learn state. The audio thread fills a
  fixed, trivially copyable snapshot and publishes it through a triple
  buffer with one lock-free atomic index; the control thread reads the
  latest whole snapshot. Not a seqlock: a seqlock copies plain data while
  it may be written, a data race by the language's rules. Neither side
  waits; no allocation, no lock. A Classic instance publishes nothing and
  its snapshot is the default: engine Classic, no paths.
- **`finisher.status`** (argument `insert=<id>`) answers the block as text
  (`contracts/api/include/sonora/api/finisher_control.h`): a first line
  `engine= role= learn= latency= paths=`, then one `path` line per path.
  The latency is shown because a number the engine knows and does not show
  is found mid-session.
- **`finisher.learn`** (argument `insert=<id>|all [start_s= end_s=]
  [revert=1]`) runs the `plugins/analyze` Learn adapter (S3, PR #1337) off
  the audio thread and writes the `learn_*` parameters of every Modern
  Finisher named in ONE atomic batched parameter write (a single
  `SetInsertParams`). The reply lists every parameter's before and after.
  `SetInsertParams` is outside the undo history by design
  (`common/model/src/apply.cpp`), so Learn is not an undo step: the way
  back is `revert=1`, one more atomic write of the last Learn's before
  values. Whether Learn joins the undo history is a separate owner and
  architect decision, not this contract's. A Classic instance is refused
  by name, never skipped silently; `all` skips the Classic ones and says
  how many. The results reach the audio thread as section 13 says
  (preallocated set, atomic index).
- **Protocol 128**: the status reply is a new text; a peer of 127 is
  refused at Hello. Both commands are catalogue ids with generated ssp/1
  tools, harmless (Learn is taken back by `revert=1`).
- **Fake**: `contracts/api/testing/include/sonora/api/fake_finisher_control.h`
  behind the `FinisherControl` interface, so the editor (S5b) and the
  acceptance tool (G4) test against the contract before the engine handler
  lands; until then the engine answers NotImplemented.
- **Amendment (2026-12-21, plan finisher.role_rack L1):** the engine
  handler for both commands is deferred. The engine may not depend on
  `plugins/analyze` (ADR-0007) and the out-of-process Finisher has no
  status channel in `contracts/plugin`. Learn is delivered as a tool step
  (`sonora-analyze finisher-learn` on stems from `mix.render_subset`,
  applied through the existing `SetInsertParams`); the status channel
  waits for its own `contracts/plugin` amendment after the owner's
  listening. Both commands answer NotImplemented until then; no new
  protocol version.

## 16. Master Loudness stage (Modern only; plan finisher.role_rack 11d)

Found by the G4 acceptance run: the rack session bounced -11.5 LUFS and
crest400 11.6 dB against the hand mix's -9.45 and 8.68. The hand mix gets
both from a soft clip followed by +7.5 dB into a true-peak limiter; the
Master had no stage that may add level.

- **Decision: option (a), a stage inside the Master.** One parameter is
  appended after `engine` on the Master only (state stays 3, `absent_value`
  0): `loud` ("Loudness", percent 0..200, step 1, default **0.0f**,
  **automatable = false**). It is a new macro like the existing
  `FIN_MACRO_PARAM` ones but with default 0 (those default 100 and are
  automatable). 0 = the stage is not built and not run: Classic ignores it,
  and Modern with `loud` 0 or absent renders bit-identical to today.
- **Chain**, as `processor.cpp` runs it: core -> paths -> `apply_level_match`
  -> `apply_match` -> **Loudness** -> `apply_guard` (the Ceiling stage). Both
  `level_match` and the A/B `match` measure the signal before the stage, so
  neither undoes it: the Loudness stage is the only place the Finisher may
  raise loudness, and only when `loud` > 0 asks. With the guard (Ceiling)
  off, the default, the stage is still allowed; the clip bounds the peaks and
  the acceptance report notes that no true-peak ceiling was active.
- **Stage**: the native Clip kernel (`org.sonora.clip`, built by the
  `PathFactory`; quality off, no oversampling, no latency) with a separate
  make-up gain in `loudness.cpp` (the kernel's Output only spans -12..+6 dB).
- **Macro, three numbers** at `loud` = 100 %: input pre-gain 0 dB, clip
  ceiling -4.7 dB (input-referred), make-up +2.0 dB; each linear in `loud`
  from 0, softness 70 %, 20 ms smoothing, data in the Modern master seed
  `loud_curve`. This is a starting calibration fitted by the dsp-engineer on
  synthetic and public programme material (pink noise with transients), not
  a spec.
- **CPU gate (ADR-0011 s.4)**: the AS Finisher Master is class D, p99.9 <=
  400 us and max <= 800 us (150 us is the Track's class C bar). The stage is
  `gated` (not built, `loud` ignored) until `bench_native_finisher_paths`
  with the stage on, q128, 48 kHz stereo, same harness as section 5 (2026-12-06),
  meets both, and the stage's own delta (loud 100 minus loud 0, Dense off)
  is reported. Dense stays gated off independently.
- **Who sets it**: Learn does not (it is per track). The G4 builder solves
  `loud` for the measured target LUFS with one `SetInsertParams`. Meeting its
  own LUFS target is a fit, not a proof: "within tolerance" is claimed only
  after a second programme (per-role stems) also lands in tolerance.
- Stays inside "only AS Track Finisher and AS Finisher Master": yes.
- **Built (M1, 2026-12-21)**: `modern/loudness.{h,cpp}`, the seed's
  top-level `loud_curve` block (the three numbers, softness, smoothing and
  the `cpu` gate; `on` is refused unless p99.9 <= 400 and max <= 800 us).
  Measured with `bench_native_finisher_paths --master-loud 128` (Modern
  Master, role None, 48 kHz stereo, 10000 blocks after 1000 warm-up,
  i7-11800H, load 0.28-0.34): loud 0 p99.9 234.7 / max 237.1 us, loud 100
  p99.9 242.3 / max 249.1 us, stage delta +7.6 us (a first run: +6.2 us).
  Inside class D, so the seed ships it `on` (those figures are in
  `loud_curve.cpu`). Re-run with the processor building it (seed on, load
  1.22-1.24): role None loud 0 p99.9 235.4 / max 241.5, loud 100 247.8 /
  280.5 us (delta +12.4 us); role Dense loud 0 276.8 / 282.5, loud 100
  283.4 / 320.1 us (delta +6.6 us). The wet/dry fade inside the
  stage keeps `loud` 0 bit-identical and a change a 20 ms ramp (the clip at
  a 0 dBFS ceiling is not the identity above its -4.2 dBFS knee).
  The parameter is appended after `glue` (ids and indices are append-only);
  "after `engine`" above means in the order of the Master's appended rows.

## 17. Master Tone and Level trim (Modern only; plan finisher.role_rack 11e)

Found by G4 round 2 (`brain/research/2026-12-22-g4-round2-spectral-gap.md`,
`planning/reviews/role-rack-acceptance.md`): at `loud` 0 the rack bounce is
3.7 LU louder than the hand bounce and `loud` (section 16) can only raise
level, so the loudness solve could not reach its target from above; after
loudness normalisation the rack is 5-9 dB too strong at 5-12.6 kHz and 4-6 dB
short at 63-100 Hz. The Master has no level trim and no broad tone control.
Both are measurements of the rack's wavs; the model that says a -4 dB shelf
takes the rms spectrum error from 2.7 to 1.7 dB is a linear model of the
stems, not a measurement of the engine.

- **Decision.** Two parameters are appended after `loud` on the Master only
  (state stays 3, `absent_value` 0, neither automatable, ids and indices
  append-only): `trim` ("Level", dB, -12..+6, step 0.1, default 0) and `tilt`
  ("Tilt", percent, -100..+100, step 1, default 0, negative = darker). Each
  stage is not run at its own 0 (a settled `tilt` 0 runs no Tone, a settled
  `trim` 0 runs no Trim); Classic ignores both, and Modern with **both** at 0
  or absent renders bit-identical to today (one at 0 removes only its own
  stage).
- **Chain**: core -> tonal -> paths -> glue -> `apply_level_match` ->
  `apply_match` -> **Tone** -> **Trim** -> Loudness (section 16) ->
  `apply_guard`. `level_match` and `match` measure before Tone and Trim, as
  they do before Loudness, so neither gives back what the operator asked for;
  the Ceiling stays last and holds the true-peak ceiling when on. With the
  guard off and `loud` 0, a Trim above 0 dB **or a `tilt` other than 0** (a
  shelf or bell boost, or the phase of a cut) can raise peaks with no clip
  behind them: no true-peak bound, and the acceptance report must say "no
  true-peak ceiling active".
- **Tone**: a minimum-phase, zero-latency pair of matched biquads per
  channel, as the tonal stage and the paths (section 11.3), not a
  linear-phase FIR (latency to align every path to, kernel cost in the class
  D budget, no audible gain for a broad move). Shape from the seed's
  `tone_curve` data: a high shelf at 4.5 kHz, Q 0.707, 0.06 dB per percent
  (+-6 dB), and a low-side bell at 80 Hz, Q 0.8, -0.015 dB per percent
  (+1.5 dB at -100 %), linear in `tilt`, monotone, exactly 0 dB at 0. The low
  side is a bell and not a low shelf so little is boosted under 60 Hz
  (Dense already carries +7.2 dB at 42 Hz): the bell's skirt is a bounded
  spill, not counted in `low_boost_max_db`, measured <= +1.0 dB at 30, 40
  and 50 Hz at -100 %. A change, on, off or from one tilt to another, is a
  20 ms glide of the sections' coefficients (below; a wet/dry fade of one
  filter set can only switch on and off). These are starting numbers for the
  dsp-engineer to confirm, not a spec.
- **Trim**: a gain, 20 ms ramp, the same on every channel, no latency, placed
  before the clip so Loudness sees the trimmed signal. Separate from `loud`:
  a signed `loud` was rejected (one knob for "clip less" and "attenuate", a
  range change to an existing parameter is not append-only, and 0 would stop
  meaning "stage off").
- **CPU gate (ADR-0011 s.4)**: class D, p99.9 <= 400 us and max <= 800 us at
  q128, 48 kHz stereo, `bench_native_finisher_paths` with the stages on over
  the section 16 baseline. `gated` (not built, `tilt` ignored) until measured:
  `tone_curve.cpu` carries the figures and `on` is refused unless both hold.
- **Who sets them**: no profile default (the HF excess is a property of the
  rack's role balance; the level of the roles is a builder item and comes
  first). The acceptance tool sets `tilt` once from the excess of the rack's
  own bounce over the targets json at 4.5-14.5 kHz (level-normalised;
  `g = clamp(-e/0.8, -6, 6) dB`, 0.8 an assumed mean response, checked on the
  re-bounce; no second iteration), then solves integrated LUFS with at most
  one of {`trim` (target below), `loud` (target above)} so the solution is
  unique.
- **What this does not prove.** Matching the target's loudness and its
  4.5-14.5 kHz excess is a fit to one programme. "Within tolerance" is claimed
  only when `sonora-analyze compare --check` passes on every measure (LUFS,
  LRA, crest, crest400, correlation, side/mid, spectrum bands), a second
  programme passes, and the owner has listened. Width, correlation and crest
  are not moved by these controls.
- Rejected: a signed `loud`; a low shelf below 120 Hz; a linear-phase FIR;
  Tone before `level_match` (it would be partly undone); Tone default in
  Dense (fits one mix); Master Learn (a per-target curve match, out of scope
  here and refused today).
- Stays inside "only AS Track Finisher and AS Finisher Master": yes. No
  protocol version.
- **Built (T1, 2026-12-22)**: `modern/tone.{h,cpp}`, `modern/trim.{h,cpp}`,
  the seed's top-level `tone_curve`, and the Master-only stages moved out of
  `processor.cpp` into `src/master_tail.{h,cpp}` (glue, Tone, Trim, Loudness,
  Ceiling; behaviour preserving, the Classic goldens and the s.16 tests
  unchanged). Settled on the plan's review notes:
  (a) as the Decision bullet now says: each stage sleeps at its own settled
  0, and only both at 0 (or absent) is the bit-identical Modern of before.
  (b) Tone transitions: both sections run as trapezoidal SVFs (Simper 2013)
  holding matched designs (Vicanek 2016); a new `tilt` designs the target
  coefficients once and `dsp::SvfRamp` moves g, k, m0, m1, m2 linearly to
  them over 20 ms. Every intermediate is a stable filter and the state keeps
  its meaning, so on, off and tilt-to-tilt are one device. The 0 dB design is
  the exact identity (m0 = 1, m1 = m2 = 0 with the poles kept), so waking
  and sleeping are seamless. Click bound (test_modern_tone_stage, 90 Hz +
  7 kHz, steps 0->+100, +100->0, 0->-100, -100->+100, +100->-100,
  +50->-50, -100->-20): the largest sample step of (out - in) around the
  change stays at or under the steadier end's (worst 0.246798 against
  0.246794), bound 2x; the same through the whole Master
  (test_modern_tone_render). Trim: a dB-linear 20 ms ramp.
  (c) the report note and test_modern_tone_render cover `tilt` != 0 with the
  ceiling off (no bound claimed, the peak printed) and on (held at -1 dBTP
  with `trim` +6 alone: -0.94 dBTP on the 16x reference meter; with `tilt`
  -100 and `trim` +6: -1.02 dBTP). Finding: with `tilt` +100 and `trim` +6
  the ceiling lets -0.79 dBTP through on the broadband-click fixture, 0.21
  dB over: its 4x detector is specified inside 0.1 dB on band-limited
  material, and +12 dB near Nyquist on clicks is outside that. The test
  pins today's figure (bound 0.3 dB) and the Classic ceiling is not touched
  here; a tighter guard for the Modern Master is a follow-up.
  (d) measured on the stage at 44.1, 48 and 96 kHz, `tilt` -100: 30 Hz
  +0.34, 40 Hz +0.62, 50 Hz +0.93, 100 Hz +1.33, 1 kHz 0.00, 10 kHz -5.75,
  16 kHz -5.96 dB; +100 mirrored (100 Hz -1.33, 10 kHz +5.75). Through the
  Modern Master (level_match on, ceiling off) the same within 0.01 dB.
  (e) the Modern bit-identical baseline is a stage-off self-compare, as in
  s.16: a fresh Modern Master that never had `tilt` or `trim` set against
  one with both 0, Dense on and off, mono and stereo, and the same after a
  use once back at 0; the stages alone are checked not to write the buffer
  at 0 (a NaN in the input stays the same NaN). No golden render is added.
  (f) `tilt` saturating at -100 with the HF excess still there leaves a
  residual that is the role balance's to fix (lever 1), not the Master's:
  the acceptance tool reports it and does not widen the range.
  CPU, `bench_native_finisher_paths --master-tone 128` (Modern Master,
  `loud` 100, 48 kHz stereo, 10000 blocks after 1000 warm-up, i7-11800H,
  load average 6.3-7.9 from other builds, so the figures are pessimistic):
  role None tilt 0 / trim 0 p99.9 254.7 / max 267.6 us, tilt +100 / trim +3
  258.4 / 263.1 us (delta +3.7 us); role Dense tilt 0 295.7 / 311.9 us,
  tilt -100 / trim -3 290.6 / 313.3, tilt +100 / trim +3 294.9 / 363.3 us.
  Inside class D. Re-run with the processor building the stage (seed on,
  load 9.1-11.5): role None tilt 0 261.8 / 319.0, tilt +100 / trim +3
  265.3 / 270.9 us (delta +3.5 us); role Dense tilt 0 305.8 / 339.7,
  tilt -100 / trim -3 304.5 / 312.7, tilt +100 / trim +3 305.9 / 397.7 us.
  The seed ships `tone_curve.cpu` `on` with that worst pair (305.9 / 397.7
  us, delta 3.5 us). A re-bench on a quiet machine (load < 1) is T2's.

## 18. Behaviour-neutral seams in Classic; Modern's quiet floor (amendment, 2026-12-22)

Classic stays frozen for **behaviour**: its output, constants and data do
not change except for security and crash fixes. A **seam** is allowed in its
code: a setter, or a constructor-injected value, whose default is exactly
the frozen constant, so that Modern can run a Classic block with another
value. A seam is admitted only with proof that Classic, and Modern without a
role, are bit-identical: the Classic goldens (`classic_render.txt`, the
`classic_state` fixtures, the WAV goldens) and the tests that hold Modern
without a role equal to Classic (`test_engine`, `test_learn`,
`test_path_macros`) pass unchanged, and a test pins each default
(`test_native_finisher_classic_defaults`). Any change to a Classic
constant, a default or data stays forbidden.

Seams added 2026-12-22 (PR "hold the trackers through a stem's bleed"):
- `FinisherCore::set_quiet_floor(power)`, default 0: an analysis frame
  under it is not learnt by the corrector;
- `Dynamics::set_freeze_power(power)`, default `kFreezePower` (1e-6);
- `LoudnessMatch::set_gate_lufs(lufs)`, default `kGateLufs` (-60).

Their one user is Modern with a role (`modern/quiet_floor.h`): -45 dBFS
mean power / -45 LUFS short-term, so a stem's bleed (-52 to -62 dBFS) is
held, not learnt, and the phrase after it is not pulled down (measured:
bleed + 5 s, -8.30 LU before, -2.00 after;
`test_native_finisher_onset_after_bleed`). It applies to the Master with a
role (Dense) too, intended for the mix bus: a fade-in or a quiet passage
under -45 LUFS keeps the level match's previous target rather than
steering to it, and the start of a programme between -45 and -60 settles
later (pink at -42 LUFS over 30 s: +0.57 -> +1.15 LU; steady state
unchanged).

The owner may ask instead for option (b): Modern-owned copies of the three
trackers outside `src/classic`, with the seams removed.

## 19. Air, high cut, notes and band width, Modern only (plan finisher.role_rack 11h, 2026-12-22)

G4 round 3 (`brain/research/2026-12-21-rack-vs-handmix-gap.md`) left three
gaps between the rack bounce and the hand mix that no existing control can
close per instance (the gap measured with the rack at `tilt` -100 %): the top
octave (air and the guitars' low-passes), the
stereo width per band of the guitar bed, and a few narrow tonal residuals
(127 Hz, 508 Hz, ripples). Section 3.3 of the plan audits what exists
(Classic `width`, the parallel `bass_mono` path, the taste layer, Tone) and
why none of it serves.

- **Decision.** Finisher-local parameters appended to state v3 like sections
  16-17; no new ADR number, protocol stays 128, no `contracts/` change.
  - Master, after `tilt`, in this order: `air` (dB, -12..+6, default 0),
    `air_hz` (Hz, log, 4-16 kHz, default 12 kHz), `hicut_hz` (Hz, log,
    4-22 kHz, default 22 kHz = off), `hicut_slope` (choice 12/24/48 dB/oct,
    default 24), then per note n = 1..4 `noteN_hz` (Hz, log, 40-16 kHz;
    defaults 125, 500, 1000, 4000), `noteN_db` (dB, -12..+9, default 0; +9, not +6, because research
    R1's best air fit needs a +6 dB bell near 9.9 kHz, Q about 2.5, at the
    old limit: capped at +3 dB the fit error is 0.94 dB against 0.5),
    `noteN_q` (log, 0.5-12, default 2).
  - Track, after `learn_taste`: `hicut_hz` (as the Master's), `hicut_slope`
    (default 48), `mono_hz` (Hz, log, 20-250, 20 = off), `width_hz` (Hz, log,
    100-2000, default 400), `width_low` and `width_high` (%, 0-300, default 100; research R2: the
    guitar bus fit asks about 205 % at width_hz 400 and 235 % at 300, past
    the planned 200 % cap). The side crossovers are LR4, 24 dB/oct.
  - Every one: `absent_value` = default, so a v3 state saved before them
    loads unchanged; not automatable (the rack tools set them once; each
    stage ramps a change over 20 ms itself); no reconfigure, no declick.
- **Chain** (Modern only; Classic asks neutral and never runs them):
  Master core -> tonal -> paths -> glue -> level_match -> match -> Tone ->
  **Air** (shelf, then high cut) -> **Notes** -> Trim -> Loudness -> ceiling;
  Track core -> tonal -> paths -> level_match -> match -> **Width** ->
  **high cut**. The matches measure before them, so neither gives back what
  the operator set. With the guard off, a boost in Air or Notes has no
  true-peak bound and the acceptance report says so (as section 17).
- **Neutral = not run.** Each stage leaves the buffer untouched when its
  ask is neutral and its ramp has settled: Air at 0 dB with the cut off,
  every note at 0 dB, Width with mono off and both widths at 100 %. So
  Classic, and Modern with every section 19 parameter at its default, render
  bit-identical to the build before (per role, Master and Track).
- **Latency 0.** Every stage is IIR (matched SVF shelf and bells,
  Butterworth SVF cascade, AS Bass Mono's complementary side crossover,
  ADR-0382); `latency()` does not depend on any of these values, for any
  role (no path-dependent latency; PDC stays exact).
- **Delivery.** The contract (PR B: parameters, inert stages `air.h`,
  `high_cut.h`, `notes.h`, `band_width.h`, the Track tail, and
  `test_native_finisher_air_width_contract` pinning ids, indices, ranges,
  defaults, absent values, state, bit-identity and latency) lands first; the
  DSP, the editor rows and `rack-finish-solve` follow (PR C). The v3 state
  fixtures `classic_state_*_v3.json` gain the new keys at their defaults
  (the save form of the same Classic values); the states saved before keep
  loading from `classic_state_*_v3_pre_air.json`; no render golden changes.
- **Follow-up.** A third side band above about 2 kHz, if the 2-8 kHz band
  cannot be held with `width_high` alone (in R2's fit the correlation above
  8 kHz stays 0.08 off).
- **Not decided here.** The "Off" readout at the top of `hicut_hz` and the
  bottom of `mono_hz` is the editor's (PR C); the CPU class is measured in
  PR C (expected unchanged; if not, Notes are cut in eco, ADR-0011 3.5).

## 20. Analyze, then hold (2026-12-29)

The owner heard the tone move through a song: every corrector follows a 3 s
memory. `hold` (appended to both variants, a count, default 0 = follow, as
before) makes the correction static.

- Each step up measures the mean Mid, Side and L/R powers over 10 s of signal,
  flat meanwhile, then holds one correction: the running correctors' own law at
  steady state (finisher/hold.h), a pure function of the measurement and the
  parameters, so Amount, Range, the limits and the target still act.
- The state keeps the measurement; a reopened session has the filter from its
  first sample.
- Level match while held is one static figure from the measurement (K-weighted,
  +-6 dB). It does not count the parallel paths or the compressor.
- The compressor and the ceiling stay dynamic: they are level dynamics.
- Analyze on the Master also selects Modern, whose sound is Classic's until
  Loudness, Trim, Tilt, Air or a role is set.
- Both Engines: the Classic core's follow path is unchanged (its goldens).
