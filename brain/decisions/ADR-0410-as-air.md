# ADR-0410: AS Air, a fixed-band equaliser with an ultra-high shelf

Status: Accepted (dsp-engineer, 2026-12-27). Built and measured: nothing yet.

## Summary

New native processor `air` (AS Air): bells at 10, 40, 160 and 650 Hz and a
shelf at 2.5 kHz, -4.5 to +15 dB each, then a boost-only air shelf (0 to
15 dB) at 2.5, 5, 10, 15, 20 or 40 kHz, and an output gain. Each end (the four
bells; the two shelves) has a Q law switch: Classic, the default, is one fixed
broad Q per band; Manual hands it to a knob. Linear, zero latency, CPU class A.
The air shelf is fitted to its analog prototype so a corner above Nyquist
keeps its shape without oversampling. It is EXPERIMENTAL (built, tested, not
installed) until the CPU is benched and the golden files exist.

## Context

Section 8 of `brain/research/2026-12-27-reference-gear-per-plugin.md` lists
the class (fixed bands, air shelf; its source E5, a maker's user guide) as
missing. Only public facts are used: the frequencies and the ranges. The owner
asked, the same day, for a Q to choose where a boost or cut falls at both ends.

## Decision

1. **Ours, not the unit's.** Classic Q: 10 Hz 0.5; 40, 160, 650 Hz 0.6;
   2.5 kHz shelf 0.6; air 0.5. The air boost ceiling (15 dB) is ours too: the
   research note gives no figure. No claim is made that any curve matches a
   unit, and no unit's output was measured.
2. **Q law.** Constant: Q does not move with gain. Manual range 0.3 to 3 for
   the bells and 0.3 to 1.4 for the shelves (above that a shelf rings).
   Changing the law glides between the two Qs.
3. **Bells** are bilinear: the highest centre is 650 Hz.
4. **Shelves.** Up to 0.2 fs, `design_matched` (Vicanek 2016). Above, the
   squared magnitude of a biquad with unity DC gain is
   `(1 + b1 t + b2 t^2) / (1 + a1 t + a2 t^2)` with `t = tan^2(w/2)`; the four
   numbers are fitted to the prototype by reweighted linear least squares
   (Sanathanan and Koerner, 1963) on 48 frequencies up to 0.47 fs and factored
   into the minimum-phase filter. First order where second is not realisable.
   It runs on the audio thread only while the corner, gain or Q moves, once per
   32 samples, without allocation.
5. **Not oversampled.** It would add latency to a linear EQ for no other gain.

## Consequences

- An offline Python check of the equations (not the C++) put the shelf within
  0.6 dB of its prototype to 20 kHz, 44.1 to 192 kHz. The suite's bar is
  0.8 dB on the processor.
- Open: build, run `native_air`, generate the golden files, bench the CPU on
  the reference machine (the fit while automating the air knobs is the risk),
  then drop EXPERIMENTAL. The site has no picture of it yet.

## Alternatives refused

- Clamping the corner under Nyquist: 40 kHz would sound like 23 kHz at 48 kHz
  and change with the session rate.
- Precomputed tables per rate: a data file to keep in step with the equations,
  and Q is continuous.
