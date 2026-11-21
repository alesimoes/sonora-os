# ADR-0333: Tonal Trim, an adaptive +/-3 dB master EQ on a fixed hop grid

Status: Proposed, 2026-11-21 (Accepted when the feature branch of plan
`dsp.master_adaptive_eq` merges). Travels with slice A, the DSP core.
Plan: `planning/plans/dsp.master_adaptive_eq.md`. Research:
`brain/research/2026-11-21-adaptive-eq.md`.

## Summary

Owner, 2026-11-21: a "smart" EQ on the Master that, in playback and in the
bounce alike, keeps measuring what is in excess or missing and corrects it by
at most 3 dB per band. Sonora Tonal Trim (`plugins/native/tonaltrim`) does it
with plain adaptive DSP, no learned model: an internal grid of FIXED hops
(128 samples at 48 kHz, 2.67 ms) decoupled from the host block by a
pre-allocated FIFO; per hop a Hann STFT (1024 Live / 2048 High) summed into
24 ERB bands 30 Hz-16 kHz; a decider with two correctors (tonal: target
shape minus the 3 s average shape; peaks: short-time excess over the band's
own neighbours and own average, cuts only) summed, dead-zoned, scaled by
depth and clamped ONCE to the range (<= 3 dB; side <= 1.5 dB in M/S); per-band
attack/release smoothing; and a linear-phase FIR (256 taps Live / 512 High)
rebuilt every hop and applied by overlap-save with a one-hop crossfade.
Latency is exact and declared: 256 samples Live, 1280 High at 48 kHz. The
output is a function of the sample stream since reset() only, so playback,
real-time and offline bounce are bit-identical for any block size.

## 1. The fixed grid (determinism = play equals bounce)

- Host blocks enter a FIFO of one hop per channel (`hop_scheduler.h`); each
  full hop runs analysis, decision and filtering, and its output is played
  during the next hop's worth of host samples. Cost: exactly one hop of
  latency. Gain: no decision ever sees the host's block size, so the same
  samples meet the same float operations in the same order
  (`test_determinism`: blocks 32/64/128/512/1000/random memcmp-identical,
  Live and High, with parameter and Linked/M-S changes mid-run).
- Parameters are taken at the next hop boundary only, so a change is
  quantised to 2.67 ms; offline and real-time bounce place it on the same
  hop when the host sets it at the same sample.
- Hop scales with the rate to stay ~2.67 ms (power of two nearest
  128 * rate / 48 kHz); windows, taps and look-ahead scale with it.
- Bit-identity holds for one binary on one CPU. Across machines (FMA, libm)
  the plan's tolerance is 1e-6; not measured here (assumption).

## 2. Analysis

- Periodic Hann, N = 1024 (Live, 21.3 ms, 47 Hz bins) / 2048 (High,
  42.7 ms, 23 Hz bins), one frame per hop: decisions every 2.67 ms, each one
  seeing 21-43 ms. Physics, not a choice: finer time decisions do not give
  finer frequency resolution (research note).
- 24 centres equally spaced on the ERB-number scale (Glasberg and Moore
  1990) from 30 Hz to 16 kHz, triangular weights between neighbouring
  centres (a partition of unity, so band powers sum to the total). A band
  narrower than a bin (30 Hz in Live) is read from its nearest bin.
- A band's level is its power over the expected Hann periodogram of a 1/f
  density through the same weights: pink noise reads flat. Neutral is
  therefore "pink": equal power per relative bandwidth.
- Shape, not level: each curve (slow average, fast average, target) has its
  mean over the active bands removed before any comparison, so a louder
  passage moves nothing.

## 3. Decision

- Tonal (slow): exponential average of band power, tau 3 s; d_slow = target
  shape - average shape.
- Peaks (fast): band power averaged over twice the band's attack time; the
  excess is the smaller of (level over the mean of its two neighbours) and
  (level over its own slow average); a cut of (excess - 1 dB) once the
  excess clears 1 dB plus four times the estimator's own scatter
  (4.34 / sqrt(dof), dof from the band's equivalent bins and averaged
  frames, x sqrt 1.5 for the trend). Without that statistical gate pink
  noise triggers cuts in the narrow low bands, where a short-time band level
  is a chi-square variable of 2-4 degrees of freedom.
- Combined c = w d_slow + (1 - w) d_fast; on when |c| >= 0.5 dB, off when
  |c| < 0.25 dB (dead zone with hysteresis); target = clamp(depth c, -R, R),
  R = range (0.5-3 dB) or min(range, 1.5) for the side. ONE clamp after the
  sum; the smoother's output is clamped again (cheap, and a range lowered
  mid-play cannot leave a gain outside it).
- Smoothing per band: attack (gain going down) 5 ms at >= 1 kHz, 20 ms at
  100 Hz, 40 ms at <= 60 Hz, log-f interpolation, never under two periods of
  the centre; release 4x; Speed divides both (0.5x-4x). A gain within 1e-6 dB
  of its target snaps to it, so an idle plugin returns to exact 0 dB.
- Silence (sum of band mean squares < 1e-6) or a non-finite frame: the
  averages freeze and the gains decay to 0. Bands outside Low/High limits or
  under 1e-11 take no part; fewer than three active bands, no correction.

## 4. Applying the gains

- Gains to curve: monotone cubic in log f (Fritsch-Butland slopes), held
  flat outside 30 Hz-16 kHz: the curve never overshoots its band values.
- Curve to FIR: zero-phase frequency sampling on a taps-point grid, impulse
  Hann-windowed and delayed by taps/2: exact linear phase under every curve
  (`test_applier`: symmetry < 1e-12), so L/R or M/S never shift in time
  against each other and linked stereo creates no L-R.
- Overlap-save with an FFT of 512 (Live) / 1024 (High) per channel per hop;
  when the curve changed, the hop is filtered by the old and the new FIR and
  crossfaded linearly over the hop. Same delay in both, so the fade is a
  smooth gain change.
- A 256-tap FIR resolves about 190 Hz (Live), 512 taps about 94 Hz (High):
  the lowest bands (30-80 Hz) cannot be shaped independently; a cut there is
  realised as a broader low shelf-like move. Accepted: those bands carry the
  slowest time constants anyway, and a narrower low cut is the static EQ's
  job (assumption on audibility, owner listening pending).
- Latency = hop (FIFO) + taps/2 + look-ahead: Live 128 + 128 + 0 = 256;
  High 128 + 256 + 896 = 1280, the look-ahead putting the analysis window's
  centre within one hop of the audio it decides for. Measured equal to the
  declaration with an impulse at 44.1, 48 and 96 kHz, both qualities.
- Stereo: Linked (default) = one curve from the per-band maximum of L and R
  powers on both channels. M/S = M = (L+R)/2, S = (L-R)/2, each with its own
  decider and curve, side clamped to 1.5 dB; switching mode re-expresses the
  kept history in the new basis at a hop boundary and restarts the deciders.
- Real time: everything (FIFO, histories, two FFT plans per path, the band
  table, the FIR spectra) is sized in prepare(); process(), set_params() and
  reset() make no heap call (`test_determinism`, operator new counted),
  take no lock, do no I/O. Non-finite input enters as 0; output is clamped
  to the float range and is never NaN. FTZ/DAZ through `dsp::DenormalGuard`.

## 5. Rejected

- A parametric biquad bank updated per block: cheap, zero latency, but 24
  overlapping bells interact (> 0.5 dB summed ripple at +/-3 dB), each
  band's phase moves with its gain (image wobble in M/S), and coefficient
  interpolation depends on the block size (breaks play = bounce). Kept as a
  possible eco path only if the FIR fails its CPU class.
- Multiplying STFT bins directly: circular time aliasing and frame
  artefacts unless the gain is zero-padded and smoothed, which is the FIR
  path with fewer guarantees.
- Two independent 3 dB limits (one per corrector): the sum could reach
  6 dB; the plan's ceiling is on what is applied.
- Neutral as -4.5 dB/oct (plan §1 working default): it contradicts the
  plan's own test 1 (pink noise must stay within 0.3 dB) and would clamp
  every pink-ish mix into a permanent 3 dB tilt. Neutral is pink; a tilt is
  a target shape (slice C), not the default.
- A learned target or detector: optional phase 2 (ADR-0334 reserved).

## 5a. Target sources (slice C)

Every source ends as one `TargetShape` (`sonora/tonaltrim/target.h`): 24 dB
values at the band centres, relative to pink noise (zero = Neutral), mean
removed, each clamped to +/-12 dB, copied into `Params::target_db`. Parsing
and resampling allocate, so they run on a worker or message thread; the audio
thread only sees the finished fixed array at a hop boundary. Resampling is
linear in log frequency, held at the ends. Sources: Neutral (zeros); factory
tilts about 1 kHz (Warm -1, Open +1 dB/oct, our own numbers); the saved JSON
`{"bands_hz": [], "db": []}` (the SDK file slot, also the shape the preset
library writes; strict, unknown keys refused); the Master Assistant's
destination curve, read from a `MasterReport` as the "after" (else "before")
diagnosis `band_db - deviation_db` over its 27 third-octave bands; a
reference's long-term spectrum report (`sonora-analyze tone`, ADR-0072,
`reference_db`, null = invalid). A measured curve needs 16 valid bands.
Files, titles and audio are never read; no name is kept.

## 6. Supposed, not measured

- The audibility claims (AM on low bands faster than 5-10 ms; one-hop
  crossfades inaudible) are textbook (research note), not listening tests.
- The pink reference uses the Hann main lobe only (neighbour bins at 0.25);
  the lowest band's bias depends on what the input holds under 30 Hz.
- CPU is measured on the development machine only (figures in the PR), not
  on the target machine of ADR-0011 §3.5.
- CPU against class C (ADR-0011 §3.5) is NOT met on the figures taken so
  far. i7-11800H, Release, 48 kHz, 128-sample stereo blocks, 60 s, machine
  under load (load average 17 on 16 threads, so p99.9 and max are
  scheduler noise, only the means are usable): mean per block Live linked
  121 us, Live M/S 153-254 us, High linked 255-338 us, High M/S 392-455 us.
  Class C asks p99.9 <= 150 us, so High (and probably Live M/S) is over
  it. Nothing is installed in slice A (no processor yet); slice B must
  either bring High to class C (a 256-sample hop in High is the plan's
  fallback, §12) or gate High off, and re-measure on an idle machine.

## 7. Amendment (slice B, 2026-11-21): the processor, and the CPU decision

The SDK processor (`plugins/native/tonaltrim`, `sonora::native::make_tonaltrim`,
id `org.sonora.tonaltrim`, state version 1) wraps `TonalTrimCore`:

- Parameters (append-only ids): `bypass`, `depth` (0-100 %, 50), `range`
  (0.5-3 dB, 3), `speed` (0.5-4x, 1), `tonal` (Tonal/Peaks, 0-100 %, 50),
  `low` / `high` (Hz limits, 30 / 16000), `stereo` (Linked | Mid/Side,
  declicked: the core rebuilds its deciders), `match` (level-matched A/B).
  50 ms smoothing; the core takes values at the next hop boundary.
- PDC: `latency()` is the core's exact figure, 256 samples Live at 44.1 and
  48 kHz, 512 at 96 kHz; the harness measures it equal to the reported one in
  Linked and M/S at 44.1, 48 and 96 kHz, and bypass is the input delayed by it.
  The owner's rule that a processor reports 0 at its defaults (2026-11-16)
  cannot hold for a linear-phase FIR; `test_native_default_latency` lists
  Tonal Trim next to the tuner and the amp as inherent, and checks 256.
- A/B: `bypass` is the base's latency-compensated crossfade. `match` scales
  the wet path by the ratio of the dry and wet 3 s mean powers (one-pole per
  sample, gain recomputed on an absolute 64-sample grid, so it never depends
  on the host block), within +/-4 dB. Mean power, not K-weighting; not
  compared with BS.1770 here.
- Quality: only Live is offered. A `quality` parameter with High as its
  second choice is appended when a run on an idle machine shows High inside
  class C (below). Nothing about a saved session changes then.

CPU decision (ADR-0011 3.5). Class C is p99.9 <= 150 us and max <= 300 us per
128-sample stereo block. No measurement taken so far is valid evidence for
either quality: the machine was never idle while the slices were built
(`uptime` load average 20-47 on 16 threads during slice B, 17 in slice A), so
p99.9 and max are scheduler noise. Slice B on i7-11800H, Release -O3, 48 kHz,
60 s of pink noise plus a tone, load average 30-33:
`bench_native_tonaltrim` printed means of Live linked 166 us, Live M/S 227 us,
High linked 458 us, High M/S 502 us (p99.9 6.2-10.4 ms, max 12-21 ms: noise).
Slice A measured Live linked 121 us, High linked 255-338 us at load 17.
The decision is the conservative one, until a quiet-machine run proves it:

- High is not offered (no `quality` parameter). Its hop-256 fallback was not
  tried; the means above say 2048 points per 2.67 ms hop is about 2-3x over
  the class even when the noise is discounted.
- Live is not proven either (linked mean 121-166 us against a 150 us p99.9;
  M/S 153-254 us), so the bundle is marked `EXPERIMENTAL` in its CMake call:
  built, tested, golden-checked, and not installed (ADR-0011 3.5). Removing
  that one word is the whole change once `bench_native_tonaltrim`
  (or `sonora-dsp-measure --processor tonaltrim --cpu`) prints p99.9 <= 150 us
  linked on an idle machine (load average under 2); if M/S stays over, M/S
  needs its own cost reduction (one analysis FFT for M and S) before it ships.
