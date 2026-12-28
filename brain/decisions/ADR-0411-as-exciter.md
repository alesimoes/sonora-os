# ADR-0411: AS Exciter, a parallel harmonic enhancer

Status: Accepted (dsp-engineer, 2026-12-27). Written without a build: the C++
is not compiled or measured; section 6 lists what is open.

## Summary

- §1: `exciter` (AS Exciter) adds to the untouched signal what two side paths
  make of it: a high side tuned 600 Hz-5 kHz and a low side tuned 50-200 Hz.
- §2: The curve is `tanh(g x + b)` through first-order ADAA; drive 0-24 dB.
- §3: Only the added signal is oversampled. Default quality is off, so a new
  instance reports 0 samples of latency (ADR-0011 amendment 3).
- §4: Listen: added plays only what is added, and a bounce ignores it.
- §5: The checks in `dsp_exciter`. §6: open.

## Context

`brain/research/2026-12-27-reference-gear-per-plugin.md` section 8: the
harmonic enhancer takes the exciter out of AS Saturator, where it is one shape
at one split and cannot be heard. Public facts of the class only: high side
tuned 600 Hz-5 kHz, low side 50-200 Hz, drive, mix. No product was measured,
fitted to or copied (ADR-0004). The saturator's exciter mode is left as it is,
so saved sessions do not change.

## 1. Topology

High side: second-order high-pass at Tune, curve, second-order high-pass at
Tune/4. Low side: low-pass at Tune, curve, high-pass at Tune/4 (15 Hz floor),
low-pass at 4 Tune. The second high-pass removes the curve's DC and difference
tones; two octaves under Tune it turns the band by about 20 degrees at Tune, so
the parallel sum does not notch there (computed: 0 dB at Tune and +5.8 dB two
octaves up at Mix 100, Drive 0; about -2.4 dB an octave below Tune). Filters
are Vicanek matched sections on the trapezoidal SVF, retuned every 32 samples
along a coefficient ramp.

Controls are per side (tune, drive, mix) rather than one drive and mix for
both: the two sides are used on different sources.

## 2. Curve

`(tanh(g x + 0.35) - tanh 0.35) / (sqrt(g) sech^2 0.35)`. The bias gives even
harmonics. A small signal comes out at sqrt(g) and a saturated one at
1/sqrt(g), so Drive gets denser rather than 24 dB louder. ADAA: Parker et al.,
DAFx-16; Bilbao et al., IEEE SPL 2017 (`common/dsp/adaa.h`, table of 8193
points over -16..16).

## 3. Oversampling and latency

`quality`: eco 2x, standard 4x, high 8x (linear-phase half-bands,
`common/dsp/oversampling.h`), off (1x, default, no latency). The input is
delayed by the oversampler's latency and added unfiltered, so Mix 0 is bit for
bit the input. ADAA averages two neighbouring samples, cos(w/2): at off that
alone is 3 dB down at 12 kHz at 48 kHz. Every default reports 0 samples
(ADR-0011 amendment 3), so the default is not moved to an oversampled quality;
the high side undoes the average with a one-pole inverse of no latency
(`AverageInverse`, pole 0.75), and `dsp_exciter` holds the default flat at
4, 8, 12 and 16 kHz. Aliasing at off stays higher.

## 4. Listen

`listen` = added removes the signal and keeps what is added, over a 10 ms ramp.
With `Transport::offline` (a bounce) the whole output plays from the first
sample (ADR-0389 section 6).

## 5. Checks (`dsp_exciter`)

Mix 0 is the delayed input; silence is exact zero; each side makes second and
third harmonics in its own range and leaves the other alone; no hole at Tune;
aliasing of the added signal at each quality; Listen never in a bounce; block
size; no heap call in process(). The harness (`native_exciter`) holds latency
at every rate and quality, non-finite input, reset, denormals, zipper, golden
and CPU.

## 6. Open

Nothing has been compiled or run. The bars in `quality.json` and the test are
estimates to be confirmed by the first run; golden files are not generated; CPU
is not measured. The bundles are `EXPERIMENTAL` (built, not installed) until
the bench holds class B.
