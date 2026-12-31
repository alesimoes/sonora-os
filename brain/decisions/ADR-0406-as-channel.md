# ADR-0406: AS Channel, a console channel strip

Status: Accepted (dsp-engineer, 2026-12-27). Built and
measured 2026-12-28; the open section says what is left.

## Summary

- §1: `channel` (AS Channel): input and polarity, high and low pass with Q,
  four band EQ with two types, compressor, gate/expander, order and
  filter-feed switches. Design: `docs/design/console-channel/`.
- §2: Filters and bands are matched designs; no oversampling, no latency.
- §3: Routing, and where each filter position sits.
- §4: The fixed voicing of the dynamics and the choices the design left open.
- §5: Click-free switching.
- §6: The criteria, checks in `dsp_channel`.
- §7: The mixer compact view, slot dots and the modern faces.
- §8: Open.

## Context

The owner asked for a console channel strip beside AS Console EQ, after the
type of large-format hardware. The design is ours, from public literature; no
product was measured, copied or fitted to (ADR-0004, ADR-0011 section 5).

## Decision

**1. Unit.** One processor, mono or stereo, with a side-chain input. Ids are in
`sonora/native/channel.h`, append-only.

**2. Filters and EQ.** M. Vicanek's matched second-order designs
(`common/dsp/biquad.h`) on trapezoidal state-variable filters, retuned every 16
samples while a control ramps. High and low pass are second order (12 dB/oct),
Q 0.5 to 3, so the gain at the corner is Q and 0.71 is Butterworth. Each is off
at the end of its travel (high pass under 20 Hz, low pass over 16 kHz), with a
10 ms crossfade. Bells follow the cookbook Q (half-gain points f0/Q apart),
shelves are half gain at the marked frequency and resonate above Q 0.71. EQ
type A clamps to +-15 dB and Q 2.5; type B uses the whole travel, +-18 dB and
Q 4. The clamp is ours. The drawn curve uses the same specs
(`src/eq_design.h`). On type A Sonora's panels show and take only what is heard:
the gain and Q knobs' travel, scale, readout and typed values end at +-15 dB and
Q 2.5 (`ui/qt/src/insert_param_range.cpp`). The parameters keep their ids and
range; a value stored past a type A limit stays stored, reads as the limit, and
is back on type B. Another host's own generic editor still prints the parameter.

A shelf whose matched numerator has no minimum phase solution (44.1 and 48 kHz,
above about 11 kHz, Q near 3 and above) had a pole or zero on the unit circle.
`design_matched` now bounds the numerator at Nyquist and keeps DC and f0 exact
(`common/dsp/src/biquad.cpp`), for every caller; at Q 2.5 or less, which is every
other shelf we ship, the coefficients are the same as before.

**3. Routing.** Input and polarity, then filters (feed "path"), then either the
dynamics and the EQ ("DYN>EQ") or the EQ and the dynamics. With feed "EQ" the
filters sit at the equaliser's place, ahead of the bands, and do not follow
"EQ in". With feed "key" the audio is unfiltered and the filters shape what the
dynamics hear (the signal at their input, or the side chain). Key listen is off
in an offline render (ADR-0389 section 6).

**4. Dynamics** (Giannoulis, Massberg and Reiss 2012; Reiss and McPherson ch. 6).
Compressor and gate read one key; their gains multiply; the mix blends the
compressor alone. Peak detection; knee 10 dB soft or hard; ratio to 100:1,
taken as infinite at the top. Attack is a 63 % time of 30 ms, or 3 ms (the
design's "per 20 dB" is read as this, the project's convention). Release, for
compressor and gate, is 0.05 to 1.2 s, default 0.4 s. Exponential release
recovers 90 % in that time (tau = t / ln 10); the compressor's linear law is
20 dB per release time. Gate: 2:1 expander with a 6 dB knee, or a gate with
hysteresis and hold on a 10 ms envelope; attack 1.5 ms or 0.1 ms; range 0 to
40 dB. No make-up beyond the knob and no
saturation: the strip is linear apart from the gain it applies.

**5. Switching.** Order, filter feed, EQ type, bell/shelf, polarity, gate mode,
external key and listen are declicked (3 ms out, 3 ms in). Section switches
(EQ, compressor, gate, knee, link) crossfade over 10 ms.

**6. Criteria.** `dsp_channel`: flat and latency 0 at the defaults; gain at each
marked frequency; Q width; type limits; filter corners; static laws,
thresholds, ratio; attack and release within 10 %; hysteresis and hold; link
and external key; order and feed; no click at any switch; drawn curve within
0.3 dB; no heap call in `process()`. `sonora-dsp-measure --processor channel`:
the common checks.

**7. On the mixer and in two styles** (design sections 5 and 7). Built in the
interface only, from the document and the telemetry every insert already
publishes; no contract changes. The Mix view bar has "Channel view" (off when a
session opens) for the compact view of AS Channel and AS Console EQ, on strips
of normal width or wider, the first such unit of the chain. The filters have no
switch, so the FLT chip only shows whether one is in; a click on it opens the
face. The slot of AS Channel has four section dots and a 2 px reduction bar.
The application has one theme, so the faceplates' modern tokens are a choice of
their own, "Modern faces" on the same bar, remembered by the machine; it colours
AS Channel, AS Console EQ and the strips' curves. A filter at the end of its
travel reads "off" in the faceplate, the generic panel and as a typed value.
Plugin-parameter automation has no lane view, so it shows no value there.

**Amendment 1 (owner, 2026-12-31): shorter release.** The travel was 0.1 to 4 s
and the exponential time was the 63 % constant, so 4 s took about 9 s to recover
90 %. Ids and state version are unchanged. State and LV2 values are seconds:
above 1.2 s they clamp, and an exponential release stored below it now runs
ln 10 = 2.3 times faster, factory presets included. A VST3 host's normalised
values (ADR-0012 section 5.2) are read on the new travel (0.05 + 1.15 n).

## 8. Open

- Measured 2026-12-28 (desktop i7-11800H, Release, 48 kHz, 128 frames, 20 s): p99.9 18.8 us, inside class A (20 us). Golden files are committed and the bundle is installed.
- The level matching of the dynamics against the hardware type is not claimed.
