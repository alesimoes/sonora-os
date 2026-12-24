# ADR-0385: Tonal Trim "Match", a static point-by-point timbre match

Status: Proposed, 2026-12-24 (Accepted when its PR merges). Travels with the code.
Plan: `planning/plans/tonaltrim.match_mode.md`. Extends ADR-0333; the adaptive mode is untouched.

## Summary

Owner, 2026-12-24: use the plugin we already have; make it reach the resolution a guitar
timbre needs. AS Tonal Trim gains a `mode` parameter (Adaptive = today, Match). Match steers
the track's long-term spectrum to a target file point by point, at equal loudness, through ONE
fixed linear-phase FIR (8192 taps at 44.1/48 kHz, declared latency taps / 2 = 4096, exact),
so the timbre moves and the notes do not. It is a new engine (`match_engine.h`), not a new
quality of the adaptive core: no 24-band decider, no per-hop FIR, no change to any adaptive
output or golden.

## Decisions

- Resolution (measured design, the finisher point-resolution study): band 80 Hz - 6 kHz,
  smoothing max(1/48 octave, 10 Hz) (about 215 independent points), control grid 1/96 octave
  (598 points), STFT 16384 (2.9 Hz bins). The grid is a `MatchGridSpec`; `kMixMatchGrid`
  (20 Hz - 20 kHz, 5103 points) is declared for the mix finisher and exercised by a test.
- Per point: gain = clamp((target - measured) x weight x depth, +-range), after a long-term
  exponential mean of the bin powers (30 s default, a running mean at the start), a level
  match over the grid (equal mean power) and a short moving average; fading to 0 dB over about
  half an octave beyond the band; the average and the gains freeze on silence.
- Tonal guard (new, needed by the plan's "notes are not copied" test): a point more than a
  few dB off the mean level of the octave around it is a partial or a gap of a held note, not
  a resonance; its weight falls as 1 / (1 + (d / 2.5 dB)^6) and the octave mean is used.
  Without it a 65 Hz harmonic series against a flat target is boosted by the whole range in
  its gaps (offline model: +12 dB).
- The FIR is designed by frequency sampling, Hann windowed, run by the zero-delay partitioned
  convolver of `common/dsp` (two kernels, both always fed, crossfaded over 4096 samples), so
  latency = taps / 2 exactly. The work is spread over successive 256-sample chunks (analysis,
  gains, design, install), nothing allocates; the FIR changes at most every `update_seconds`.
- Target file: the same JSON plus an optional `weight` array (0..1), up to 16384 points,
  resampled onto the grid in log frequency; the one `target` slot feeds both modes
  (the adaptive reader still takes only <= 128 points and no weight).
- Parameters appended (ids never move): `mode` (reconfiguring: read at prepare, latency changes
  there), `match_range` (0.5 - 12 dB, default 6), `match_average` (1 - 600 s, default 30).

## Consequences

- Match costs two partitioned convolutions per channel plus one 16384-point FFT per 8192
  samples; the ADR-0011 3.5 figure is a measurement to take on the target machine
  (bench_tonaltrim does not cover Match yet), and the 4096-sample latency is not live-monitoring
  material: it is a mixing and mastering mode.
- `depth` is shared with the adaptive mode and defaults to 50 %: Match at the default applies
  half the correction. Changing the shared default would move the adaptive mode's default
  output and goldens, so it is not changed here; set Depth to 100 % for a full match (a
  Match-only default is a follow-up if the owner wants it).

## CPU class: measured, and the fix (2026-12-24)

`bench_native_tonaltrim_match` on an i7-11800H, 60 s, 22500 blocks of 128 at 48 kHz, first
version: mean 57.6 us, p99.9 261.2 us, max 458.2 us, against class C's 150 and 300 us
(quality.json). The mean was fine; the top 0.1% of blocks were the FIR redesign (30 in 60 s).
Fix, all inside the engine so the sound is unchanged:

- Every transform and long loop became a slice: `SlicedFft` (a pausable radix-2 FFT, tested
  against `dsp::Fft`), the real-FFT packing written out, the gains in pieces, the magnitude
  exponentials in pieces; one slice of at most `kMatchSliceUnits` (4096) work units per step.
- One step per 128 samples, on the half of the convolver's 256-sample block that its own block
  transforms do not use.
- The kernel is written a few partitions per step (`ConvolutionKernel::begin_set` /
  `set_partition`, `set()` is exactly the two) into the kernel whose crossfade weight is 0; the
  4096-sample crossfade and the exact latency taps / 2 are unchanged.
- A job takes about 55 steps (7000 samples) against 64 steps per analysis hop.

Expected, not measured: no block carries more than a slice (an estimated 15-25 us) over the
convolver's own cost, so p99.9 and max should fall to the mean's neighbourhood. If the re-run of
the bench still misses the class, Match has to be gated off (a compile-time switch hiding
`mode` = Match) until an eco setting meets it; none is added now.
