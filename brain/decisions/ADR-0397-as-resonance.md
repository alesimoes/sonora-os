# ADR-0397: AS Resonance, a spectral resonance and harshness suppressor

Status: Accepted (dsp-engineer, 2026-12-27). Written without a build: the C++
is not compiled or measured yet; section 7 lists what is open.

## Summary

- §1: `resonance` (AS Resonance) splits the signal into overlapping Fourier
  frames, lowers the bands that stand out of their surroundings while they do,
  and adds the frames back. Linear phase; latency 2560 samples at 44.1 and
  48 kHz, exact and reported.
- §2: Bands of 1/24 octave (one bin below about 1.2 kHz).
- §3: Detection is a ratio, band power over the mean power of the half octave
  around it, so it is independent of level. Depth, Sharpness, Detect, Max cut,
  Attack, Release, Low and High limit.
- §4: Linked, mid/side, mid only, side only; Listen: delta. A frame's work is
  spread over the callbacks of the next hop; the output is the same for any
  block size.
- §5: The current cuts are published as curves and drawn on the panel.
- §6: The criteria, each a check in `dsp_resonance`.
- §8: AS Vocal Balance leaves the plug-in lists where AS Resonance is
  installed and usable. Saved sessions and Vocal Glue still load it.

## Context

The owner's mix "screams" on a phone. Measured
(`brain/research/2026-12-27-mastering-tools.md` 3.4): a narrow peak at 9.2 kHz
and cymbal bursts up to 5 dB larger than the reference's. The de-esser has one
band. AS Vocal Balance has 3 to 5 bands at set frequencies and does not find
resonances: +12 dB at 660 Hz was cut 0.0 dB
(`brain/research/2026-12-27-reference-gear-per-plugin.md`). That document asks
for a spectral suppressor with depth, sharpness, attack, release, mid/side,
delta and a live graph. The class of tool is public knowledge; the design here
is ours, from the literature cited in the source, and is not compared with or
fitted to any product (ADR-0004, ADR-0011 section 5).

## Decision

**1. Path.** Weighted overlap-add (Crochiere, 1980), root-Hann windows, 2048
points at 44.1/48 kHz (the nearest power of two in time at other rates), a hop
of a quarter window. Gains are real, so phase is linear; unit gains give the
input back. Mix and delta are applied to the same gains, so output + delta is
the input. Latency = window + one hop.

**2. Bands.** Mean power per bin in 1/24-octave bands up to 20 kHz.

**3. Detector.** Power averaged over 30 ms; a triangle of bands (half width 0
to 6 bands, Sharpness) over the mean of the half octave around it, the
triangle left out. A mean of power, not of decibels: harmonics then count as
each other's surroundings and a voice is not flattened. 6 dB soft knee, times
Depth, at most Max cut, one-pole attack and release per frame. Under about
-100 dBFS broadband nothing is judged. The limits fade over 1/6 octave.

**4. Load.** The transforms, the detector and the overlap-add are cut into
units and run in proportion to the samples that arrive (`SlicedFft` of Tonal
Trim's core, as the Finisher links it). Cost: one hop of latency. Both
channels share one complex transform.

**5. Panel.** Curves `reduction` and `reduction_side` (128 points, dB), meter
`gr` (deepest cut).

**6. Criteria** (test bounds; in brackets the figure of a numerical model of
the same algorithm, NumPy, 48 kHz, 2026-12-27; not a measurement of the C++).

| Criterion | Bound |
|---|---|
| Tone in noise at 1.5, 3, 6, 9.2, 14 kHz, full depth | cut over 8 dB [9.5 to 18.8] |
| The same at the defaults | cut 5 to 9.2 dB [6.6 to 9.0] |
| An octave away from it | under 0.15 dB [0.03] |
| Cymbal strokes with a 9.2 kHz partial: its stand over the half octave | falls over 5 dB [10.5 to 2.3] |
| The wash of those strokes, 4.2 to 7 kHz | under 0.2 dB [0.02] |
| Noise, any third octave | under 0.15 dB [0.03] |
| Noise bursts (hits), 1 to 16 kHz | under 0.2 dB [0.1] |
| Harmonics of a 220 Hz note | under 0.3 dB [0.07] |
| The same signal 42 dB lower | same output, scaled, within 1e-5 |
| A tone that lasts 1 s | cut over 10 dB during [19.8], under 0.5 dB before and from 0.6 s after [0.05] |
| Max cut 3 dB | -2.8 to -3.1 dB [-3.00] |
| Output + delta against the input; depth 0 against the input | within 1e-6 |
| Block sizes 1 to 1700; heap calls in `process` | identical; none |

**7. Open.** Nothing was compiled or run (builds are made together at the end
of the day's integration). Unmeasured: every bar of `quality.json`, the CPU
(class C, 150/300 us, is a target) and the panel. The golden files do not
exist: `native_resonance` and the host fixture stay red until
`sonora-dsp-measure --processor resonance` has recorded them with
`--regen-golden` and they are committed. If the CPU is over class C the
bundle is gated (`EXPERIMENTAL`) until it has an eco mode (ADR-0011 3.5).

**8. AS Vocal Balance.** `ui/qt/src/plugin_offer.h` withholds it from the
chooser and the plug-in manager when an AS Resonance of the same width is in
the catalog and usable. Only the lists change: the bundle, its id and its
state stay, and the Vocal Glue chain keeps using it.

## Alternatives

- More bands in AS Vocal Balance: serial bells still sit at set frequencies.
- Bells steered by a spectrum analysis, zero latency: a few moving peaks at a
  time, minimum phase, and a moving bell is itself audible. A cymbal has
  dozens of partials.
- A mean of decibels as the surroundings: finds more in dense spectra and
  takes a voice's harmonics for resonances.
- Whole frames in one callback: 2048 samples of latency instead of 2560, and
  one callback in four carrying all the work.

## Consequences

53 ms is for mixing and mastering, not for monitoring a take. `SlicedFft` now
has three users and belongs in `common/dsp`: a follow-up of its own.
