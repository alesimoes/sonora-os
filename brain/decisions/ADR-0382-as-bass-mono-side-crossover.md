# ADR-0382: AS Bass Mono, a complementary crossover on the side signal only

Status: Accepted (dsp-engineer for the architect, 2026-12-17; plan
`planning/plans/as-bass-mono.md`). Owner request: double-tracked metal guitars
hard left and right with a solid, mono-safe low end.

## Summary

- §1: `bass_mono` (AS Bass Mono) folds the low end of the stereo side toward
  the centre below FREQ and leaves everything above as wide as the user sets.
- §2: M = (L+R)/2 is never touched. S = (L-R)/2 goes through a crossover and
  is recombined, S' = wL LP(S) + wH HP(S), L' = M + S', R' = M - S'. L'+R' =
  L+R for every setting.
- §3: Five parameters: bypass, Mono below (20-500 Hz, default 90), Slope
  (6/12/18/24 dB/oct, default 12), Width low (0-100 %, default 0), Width high
  (0-200 %, default 100). Ids are append-only.
- §4: Transparent at equal widths (S' = w S, no phase), bit-exact copy at
  100 %/100 % and in bypass, latency 0, no allocation in `process`.
- §5: Alternatives rejected: a point-drawn curve (filter bank or FIR: phase
  sums and ripple, or latency), a linear-phase mode, high-passing the whole
  signal, a Linkwitz-Riley second-order and Butterworth third-order pair with
  the high leg inverted (it turns the side over above the corner).

## Context

Hard-panned double-tracked guitars put the same low-frequency energy out of
phase between the channels; folded to mono it cancels, and on vinyl-style or
club playback it is unstable. AS Imager already narrows a low band, but with
fixed crossover slopes of one kind and a three-band structure. This is the
single-purpose tool: one frequency, one slope, two widths.

## Decision

### Algorithm

The side crossover (`plugins/native/bass_mono/src/side_crossover.{h,cpp}`)
gives two legs, scaled by the two widths. Every pair is a flat all-pass in
sum, and its legs are in phase or in exact quadrature, so the two widths mix
without a notch:

| Slope | Legs | Level of a leg at FREQ |
|---|---|---|
| 6 dB/oct | first-order, LP + HP = 1; quadrature | -3 dB |
| 12 | Linkwitz-Riley 2, high leg inverted, both legs through a first-order all-pass at FREQ | -6 dB |
| 18 | third-order Butterworth, LP + HP, quadrature | -3 dB |
| 24 | Linkwitz-Riley 4 (Linkwitz, JAES 24(1), 1976), in phase | -6 dB |

Deviation from the plan, found while writing the tests: the plan inverted
the high leg for 12 and 18 dB/oct "for an all-pass sum". The sum of those is
+1 at DC and -1 at high frequency, so the default setting (12 dB/oct, width
low 0, width high 100) would have turned the side over above FREQ, swapping
left and right there. For 12 dB/oct the all-pass on both legs restores the
high end to +1 (the sum becomes a second-order all-pass, the same phase as
the 24 dB/oct one). The third-order Butterworth pair needs no inversion at
all: |1 + s^3| = |(s+1)(s^2+s+1)| on the imaginary axis, so LP + HP has unit
magnitude, +1 at both ends, and the measured bump of the plan (0.5 dB) is 0:
the response is monotonic between the two widths. A cascade of first-order
high-passes with LP = 1 - HP was tried first and rejected: its legs drift
past 180 degrees, so with width low 10 % and width high 100 % at 18 dB/oct
it notches by 25 dB.

Filters are topology-preserving one-poles (Zavalishin, 2012) and the imager's
bilinear, prewarped SVF, so the all-pass identity holds in the digital pair
exactly. Only the side sees the crossover's all-pass phase, and only when the
widths differ. To make leaving the equal-width path continuous (without a
phase step), the crossover output is blended in over a 5 % difference of the
two widths; at exactly equal widths S' = w S.

### Real time

All state is fixed-size members; nothing is allocated in `process`. The
crossover always runs, so its state is warm when the widths part. FREQ and
both widths are smoothed (20 ms); coefficients follow the smoothed FREQ every
32 samples. A SLOPE change crossfades the old and the new crossover over
10 ms (the new one starts cold; the output stays continuous). Mono input
passes through. CPU class N0: at most seven one-pole or SVF sections on one
channel.

### Tests

`dsp_bass_mono` (`plugins/native/bass_mono/tests/test_bass_mono.cpp`): mono
fold <= 1e-6, bit-exact 100 %/100 % and bypass, equal widths, the response at
FREQ/4, FREQ and 4 FREQ per slope within 0.5 dB of the analytic curve,
monotonic between the widths, defaults (30 Hz: -20.0 dB, an LR2 leg at a
third of the corner, so the bar is -19.9 dB; plan said "< -20 dB"), a
frequency sweep with slope switches, mid untouched, no heap call. The harness
suite `native_bass_mono` adds the common checks, a zipper sweep on a
side-only tone and the golden files.

## Consequences

- A 12 or 24 dB/oct crossover adds an all-pass phase to the side below and
  above FREQ when the widths differ; with equal widths there is none.
- A point curve, a side solo and a correlation meter are out of scope; a
  point curve can append parameters later without changing ids.
