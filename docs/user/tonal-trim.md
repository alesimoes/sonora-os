# Tonal Trim

## What it is

Sonora Tonal Trim is an insert for the Master, placed last before the
limiter. It listens to the mix in 24 bands and nudges each band by at most
3 dB towards a target tonal balance. It is adaptive DSP, not a loudness tool
and not a learned model: it never changes the overall level on purpose, and a
correction bigger than 3 dB is a problem in the chain before it (ADR-0333).

## Status

The plug-in is built and tested but marked EXPERIMENTAL: it is not installed
in the image until a measurement on an idle machine shows it inside its CPU
class (ADR-0333 section 7, ADR-0011 section 3.5). Only the Live quality
exists. The pages below describe what the processor does today.

## Controls (in the generic Insert panel)

| Control | Range | Default | Does |
|---|---|---|---|
| Depth | 0 to 100 % | 50 | scales the whole correction |
| Range | 0.5 to 3 dB | 3 | the ceiling on any band; never above 3 dB |
| Speed | 0.5 to 4x | 1 | divides the time constants: higher reacts faster |
| Tonal / Peaks | 0 to 100 % | 50 | 100 % follows slow trends only, 0 % only short peaks |
| Low limit, High limit | 30 Hz to 16 kHz | 30 / 16000 | bands outside are left at 0 dB |
| Stereo | Linked, Mid/Side | Linked | Mid/Side limits the side channel to 1.5 dB |
| Level match | off, on | off | with A/B, scales the processed path to the loudness of the dry one (within 4 dB) |
| Target | Neutral, Warm, Open, File | Neutral | the balance it aims at |
| A/B (bypass) | | | switches between processed and raw, latency-compensated |

Neutral is a pink-noise tilt of -4.5 dB per octave with the mean removed.
Warm and Open are two built-in shapes. Changing the target glides over
250 ms, so it never steps.

## Latency

256 samples at 44.1 and 48 kHz (5.3 ms at 48 kHz), 512 at 96 kHz. It is
reported to the host, and bypass is delayed by the same amount, so A/B and
the rest of the mix stay aligned. A silent input lets the gains settle to 0 dB.

## Limits

- Target File reads a JSON shape of 24 values from the plug-in's file slot.
  The panel's File button chooses it; the button is only there when the
  engine offers file slots, so with an older engine a file reaches the
  plug-in only through saved state. A bad file is refused with a reason, shown
  until you dismiss it, and the previous shape stays.
- The panel above the controls shows one bar per band of what the trim is
  doing now, the Range as a guide, a mark for the excess the analysis found,
  the input and output levels and a lamp for saturation. When 3 or more bands
  stay held at the Range for about a second, it says so and what to change.
  With no data from the plug-in (stopped, or not yet started) the bars are
  not drawn: an empty plot is not a trim doing nothing. The frequency handles
  on the plot, the spectrum and the Master Assistant sources are later.
- The correction is the same on play and on bounce: it runs on a fixed grid
  independent of the buffer size, so a real-time and an offline bounce match.

## What it does not do

It does not raise or lower the loudness of the mix, does not compress, and
does not learn from other recordings. It never moves a band more than the
Range, and never more than 3 dB.
