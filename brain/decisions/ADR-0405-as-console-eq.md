# ADR-0405: AS Console EQ

Status: Proposed (built and measured 2026-12-28). Date: 2026-12-27.

## Summary

A new native processor, `org.sonora.console_eq` ("AS Console EQ"): the three-band
console module of the research note of 2026-12-27 (section 8), drawn and voiced
by us, with its own console-module faceplate and a response drawer (design:
`docs/design/console-channel/`, plan `planning/plans/native-console-eq.md`).
It adds no dependency and changes no contract. Measured 2026-12-28 (desktop i7-11800H, Release, 48 kHz, 128 frames, 20 s): p99.9 12.9 us, inside class B (60 us). Golden files are committed and the bundle is installed.

## Decisions

1. **Chain.** Drive, iron core (common/dsp `OutputStage`, 5 Hz corner, 0.7 V s,
   not oversampled), divided by the drive; then 18 dB/oct high pass, low, mid,
   high, polarity, output. Drive colours and does not change level. Latency 0.
2. **Filters.** Matched second-order designs (Vicanek 2016) as trapezoidal SVFs;
   coefficients ramp over 16 samples; stepped frequencies glide over 20 ms;
   OFF fades a band's gain (the high pass crossfades); BELL is declicked.
3. **Q beyond the hardware** (owner, 2026-12-27): on every band and on the high
   pass, with the meaning in `docs/plugins/as-console-eq.md`.
4. **EQ IN** takes the filter and bands out and leaves the core; the insert's
   bypass takes the whole unit out.
5. **CPU class B** (one core per channel, at most five biquads). Unmeasured.
6. **Editor.** 330 x 544 module plus a 420 wide response drawer, its own design
   size (`FaceplateView` scales it to width and height, never above 1). CURVE
   sits on the module so the drawer can be brought back; OUTPUT is on the module
   for the same reason (the mockup had it in the drawer). The shared parts
   (`FaceDualKnob`, `FaceLitButton`, `FaceLadder`, `FaceChain`, the `cap` look
   of `FaceKnob`) are for AS Channel too.
7. **On the mixer** the compact view (curve and four settings) and the plain
   slot name are built with AS Channel's strip work (ADR-0406 section 7). The
   modern colours of this faceplate are not built.
