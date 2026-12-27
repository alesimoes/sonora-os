# ADR-0409: AS Punch, a digitally controlled analogue-style compressor

## Summary

Accepted. AS Punch (`plugins/native/punch`, `org.sonora.punch`) is a
feed-forward compressor in the log domain (Giannoulis et al., JAES 60(6),
2012) with: input gain into a fixed threshold per ratio; attack 0.05-50 ms and
release 0.05-3.5 s as 63 % times; nine curve positions (1:1 to limit, a 10:1
optical style, all buttons); two static distortion colours; eco (default, no
latency), 4x and 8x. It ships EXPERIMENTAL (not installed) until benched and
until its golden files exist. Facts about the reference class:
`brain/research/2026-12-27-reference-gear-per-plugin.md` section 8 (public
descriptions only; nothing is measured, fitted or copied, ADR-0004).

## Decisions

- Behavioural, not a circuit model: no published schematic of the class is
  available to us, so there is no SPICE reference. The bars are the laws
  below, measured by the suite.
- Curves (threshold dBFS peak / knee dB / ratio): 2:1 -20/24; 3:1 -17/18;
  4:1 -15/12; 6:1 -13/9; 10:1 opto -14/18; 20:1 -10/4; limit -8/1 (1000:1);
  all buttons -18/8 (20:1). Our numbers.
- Opto: a second follower charges from the first in 0.3 s and releases
  20/3.5 times slower than the knob (20 s at its end); reduction is the larger
  of the first and 0.6 of the second. No separate slow attack.
- All buttons: attack + 0.3 ms, release x 0.6, colour drive x 2, and odd
  colour even when the switch says clean.
- Colour: even = tanh biased by 0.15 with a 5 Hz DC blocker; odd =
  tanh(1.2x)/1.2; unity slope at zero. No ADAA: its half-sample delay would
  comb against Mix in eco; standard and high oversample instead.
- Eco is the default (owner, 2026-11-16: a new insert never moves delay
  compensation). Its aliasing with fast timing and colour is reported by the
  suite, not held.
- Detector high-pass fixed at 100 Hz (matched design); stereo link a switch.
- CPU class A, unverified.

## Consequences

Open before it is installed: bench on the reference machine, golden files,
then remove EXPERIMENTAL in `plugins/native/punch/CMakeLists.txt`.
