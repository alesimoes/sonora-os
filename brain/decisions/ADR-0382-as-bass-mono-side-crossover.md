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
- §4: Equal widths scale the side's magnitude at every frequency (amended, see
  Amendment 1), bit-exact copy at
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
exactly. Only the side sees the crossover's all-pass phase (see Amendment 1
for what happens as the widths approach each other).

### Real time

All state is fixed-size members; nothing is allocated in `process`. The
crossover always runs, so its state is warm when the widths part. FREQ and
both widths are smoothed (20 ms); coefficients follow the smoothed FREQ every
32 samples. A SLOPE change crossfades the old and the new crossover over
10 ms after a warm-up (Amendment 2). Mono input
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

- A 12 or 24 dB/oct crossover adds an all-pass phase to the side, at every
  pair of widths (Amendment 1); only exactly 100 %/100 % is a bit-exact copy.
- A point curve, a side solo and a correlation meter are out of scope; a
  point curve can append parameters later without changing ids.

## Amendment 1 (2026-12-17): no blend with the dry side

The original text made leaving the equal-width path "continuous" by mixing
S' = (1 - m) wH S + m (wL LP + wH HP), m = min(1, |wL - wH| / 0.05). The two
terms differ by the crossover's all-pass phase, which is -1 at FREQ for the
12 and 24 dB/oct slopes, so for 0 < m < 1 they subtract: with wL 97.5 %,
wH 100 % (m = 1/2), 24 dB/oct the side fell to about 0.6 % at FREQ, a notch
between two widths that are 2.5 % apart. The continuity claim held for the
phase only, and the magnitude was wrong.

Decision: the blend is removed. There is one path for every pair of widths,
S' = wL LP(S) + wH HP(S). Its magnitude lies between min(wL, wH) and
max(wL, wH) at every frequency and every slope (legs in phase or in exact
quadrature, section 2), and it is continuous in wL and wH, phase included, as
there is no switch. The price: with equal widths the side is w times the
all-pass of the slope (a phase shift for 12, 18 and 24 dB/oct; 6 dB/oct sums
to exactly 1, so it stays a pure scale). Phase-coherent interpolation from the
dry side would need the zero-phase 1/(1 + x^4) leg, which is not causal.
Exactly 100 %/100 % stays a bit-exact copy (a phase-only difference, same
magnitude). Regression: `test_close_widths_no_notch` (wL 90-99.9 %,
wH 100 %, four slopes, side within the widths +-0.5 dB) and the curve test in
`ui_bass_mono_curve`. Golden files are unchanged (widths 25 %/130 %).

## Amendment 2 (2026-12-17): a slope switch warms the new crossover and never drops an old one

Review of the 10 ms crossfade found two faults. (1) The new crossover started
with zero state on a running signal. Its high leg is `x - LP(x)`, so the
lowpass state it lacked came out as a bass transient on the side; the lower
the corner and the higher the order the longer it rings (at 20 Hz a first-order
pole has tau 8 ms, longer than the fade). (2) A second request inside the
fade copied the new crossover over the old one that still weighed `1 - a`:
a step in the output.

Decision: a switch has three stages and two crossovers, the active one and the
candidate. Warm-up: the candidate is fed the side signal and its output is
discarded, while the output stays on the active crossover; it lasts
`10 / (2 pi f)` seconds at the corner when the switch starts (80 ms at 20 Hz,
a floor of the fade length), about ten time constants of the slowest pole.
Fade: 10 ms, the output is `(1 - a) active + a candidate`; at its end the
candidate becomes active. Both stages follow the smoothed FREQ. A request
during the warm-up restarts the warm-up on the new slope (the output is
unchanged), one back to the active slope cancels it, and one during the fade
waits for the fade to end, so no weight is ever dropped. The cost is a
switch that takes effect up to about 90 ms later, which a slope change (a
stepped, rarely moved control) accepts. `begin_chunk` no longer sets the
frequency twice on a switch. Not a latency: reported and measured latency
stay 0 (the all-pass phase delay, like the imager's, is excluded from
`default_latency`'s cross-correlation check and held by the suite).

Regression tests, written to fail on the old code: `test_slope_switch_leak`
(a 40 Hz side tone, corner 20, 40 and 60 Hz, every slope pair: for 100 ms
after the switch the side stays within the sample-wise band of the old and
the new settled outputs, +-1e-3), `test_double_switch_no_step` (four requests
within 5-15 ms: third difference below 1e-3, ends at the last request), and
`test_automation` now carries switches 100-300 samples apart.

## Amendment 3 (2026-12-23): a phase-true slope

The crossover legs of slopes 6-24 sum to an all-pass, so the side S' leads the untouched mid by 56 deg
at 4 FREQ (12 dB/oct, wL 15 %) and a hard-panned source leaks into the other channel at -6 dB at 400 Hz
(FREQ 110 Hz), -17 dB at 1.5 kHz. Magnitude is flat; the phase is not, and the ear hears the mids move.
No causal zero-latency S' = wL L + wH H with a fold steeper than 6 dB/oct keeps the high band in phase
with the mid: a zero of order m >= 2 at DC leaves H - 1 ~ 1/s at high frequency (a lead of ~1/x rad) which
only extra lead, never lag, can follow. A mid all-pass (L'+R' = L+R lost) and a linear-phase split
(latency) were rejected. Decision: slope choice 4, "Clean": low = (one-pole at FREQ)^2, high = S - low,
S' = wH S + (wL - wH) low. Legs sum to exactly 1: no all-pass, no cancellation, S' in phase with M within
1.3 deg at 4 FREQ and 0.1 deg at 10 FREQ for every width pair; the magnitude lies between the widths
except a peak of at most 1.25 dB x (1 - wL/wH) near 1.4 FREQ. The fold is 6 dB/oct below FREQ, so the
default-style attenuation of slopes 12-24 (-20 dB at FREQ/3) is not offered here. Parameter ids, the
range's lower bound and slopes 0-3 are unchanged; the `slope` range grows to 0..4 and the default stays 1,
so saved sessions load and sound as before. L'+R' = L+R, latency 0, 100 %/100 % bit-exact copy hold.
The Finisher's LR4 use of the kernel keeps the all-pass lead; its fix is a separate item.

## Amendment (2026-12-27): v2

`clean_law` 1 puts Clean's -6 dB point on the dial and is where a new insert starts; the copy at
100 % / 100 % is faded in and out; `monitor` plays what is removed; low-end meters. Slopes 0-4 and the
port defaults are unchanged. See ADR-0388.
