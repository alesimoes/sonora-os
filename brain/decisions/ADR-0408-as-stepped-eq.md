# ADR-0408: AS Stepped EQ, a discrete four-band equaliser

Status: Accepted (dsp-engineer, 2026-12-27). Written without a build: the C++
is not compiled or measured; section 6 lists what is open.

## Summary

- 1: `stepped_eq` (AS Stepped EQ), four bands in series, seven stepped
  frequencies each, +/-12 dB, output level.
- 2: Proportional Q on every bell: 0.6 at 0 dB, linear in the gain's
  magnitude to 2.2 at 12 dB.
- 3: Low and high are shelf (default) or peak, with a Q switch: AUTO (default,
  the law), 0.5, 1, 2, 3.
- 4: Matched sections at the session rate, linear, zero latency.
- 5: EXPERIMENTAL: built, not installed, until benched.

## Context

`brain/research/2026-12-27-reference-gear-per-plugin.md` section 8 lists the
American discrete equaliser as missing: four bands, seven frequencies each,
+/-12 dB, bandwidth narrowing as gain rises, outer bands peak or shelf; the Q
law is the point. The owner also asked for a Q control at the low and high
ends.

## 1. Frequencies and gain

| Band | Steps |
|---|---|
| Low | 30, 40, 60, 100, 200, 300, 400 Hz |
| Low mid | 80, 150, 200, 300, 500, 700 Hz, 1 kHz |
| High mid | 800 Hz, 1.5, 2.5, 3.5, 5, 8, 10 kHz |
| High | 2.5, 5, 7, 10, 12, 15, 20 kHz |

The sets are ours, chosen for the same ranges of the class; the source gives
their number, not their values. Gain is continuous rather than switched in
steps, so automation and recall stay fine.

## 2. The Q law

Q = 0.6 + 1.6 * |gain| / 12, in the cookbook bell whose Q is the bandwidth at
half the gain in dB. Boost and cut are mirror images. The public description
says only that the band narrows as the gain rises: the two ends and the
straight line are our choice, not a measurement of any unit.

## 3. Outer bands

Shelf or peak per band; the change is declicked. AUTO gives the law to a peak
and Q 0.707 to a shelf. A held Q applies to both, on a shelf also as the number says (no bound; 2026-12-27, the owner asks that
each control do what it reads).

## 4. Design

`common/dsp` `design_matched` (M. Vicanek, "Matched Second Order Digital
Filters", 2016), trapezoidal SVF, coefficients ramped per 16-sample block; no
bilinear cramping and no oversampling, so no latency. Frequency and Q switches
glide over 20 ms. No saturation or transformer model is claimed.

## 5. Panel

A four-unit rack (`plugin_face_racks_more.cpp`): a column a band, gain knob
over a frequency dial; PEAK switches and Q selectors under the outer bands,
output in the middle. Our own name; no maker's artwork.

## 6. Open

- Nothing compiled, run or measured: the suite's bars (`quality.json`) are
  first bars.
- Golden files not generated; CPU (class A target) not measured.
- `EXPERIMENTAL` in `CMakeLists.txt` is removed once both are done.
- The faceplate's words are not yet checked for overlap by `ui_faceplates`.
