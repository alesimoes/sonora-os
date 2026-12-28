# ADR-0415: AS Filter, a resonant ladder low-pass with an envelope

Status: Proposed (dsp-engineer, 2026-12-27). Built and
measured 2026-12-28; the open section says what is left.

## Summary

- §1: `filter` (AS Filter): four trapezoidal one-pole stages, inverted feedback,
  one saturator at the summing point, output after stage 2 or 4.
- §2: Cutoff 50 Hz to 12.8 kHz, resonance to self-oscillation, envelope
  +/-5 octaves, smooth or fast, drive, mix, output.
- §3: Oversampling is a `quality` choice (2x, 4x, 8x, off). Off is the default:
  no latency (owner, 2026-11-16).
- §4: Bounded under any modulation by construction.
- §5: The criteria, checks of `native_filter`.
- §6: Measured, installed.

## Context

The suite has no creative filter
(`brain/research/2026-12-27-reference-gear-per-plugin.md`, section 8). The
public facts of the class: cutoff over 8 octaves, resonance to oscillation,
envelope to 5 octaves, 2 or 4 poles, smooth or fast. The design is from the
literature; no product is measured, copied or fitted (ADR-0004, ADR-0011 §5).

## Decision

### 1. Circuit

The ladder topology with each integrator discretised by the trapezoidal rule
and the delay-free loop solved in the sample (V. Zavalishin, The Art of VA
Filter Design, 2018). Prewarping makes the cutoff and the oscillation
frequency exact. One `tanh` at the summing point (after S. D'Angelo and
V. Valimaki, ICASSP 2013), the implicit equation solved by two Newton steps.
Not modelled: a saturator per stage, component mismatch, noise. No SPICE or
hardware reference was available, so no claim of matching a circuit is made.

### 2. Parameters

Feedback k = 4.5 x resonance, oscillating from k = 4 (about 89 %). Input makeup
1 + k/2 gives back half the pass-band loss. The 2-pole setting moves the output
tap only; the loop closes round four stages, so it resonates too. Drive is
divided out after the filter. Above k = 4 a -120 dBFS seeded noise starts the
oscillation; below it silence stays silent. The envelope is a peak follower on
the louder channel: smooth 15/250 ms, fast 1/60 ms. The cutoff is held to
20 kHz and 0.45 of the running rate.

### 3. Oversampling and latency

`Oversampler` (linear-phase half-bands) at 2x, 4x or 8x; its integer latency is
reported and the dry path delayed by it. The default is off, because every
processor's default reports zero latency.

### 4. Bound

The `tanh` output is within 1 and each stage state obeys
s' = (1 - 2G) s + 2G v, so |s| <= max(1, g) whatever the sequence of g. g is
below 1 with oversampling; at 1x it reaches about 6 at a 20 kHz cutoff.

### 5. Criteria

Magnitude within 0.2 dB and phase within 2 degrees of the analytic ladder
(the latter after the reported latency); oscillation frequency within 1 %;
decay under the edge; envelope opens and shuts; peak under 8 with hot noise and
jumping cutoff; aliasing below -80 dBc (4x, drive 12 dB, -18 dBFS); the common
latency, non-finite, reset, denormal, zipper, golden and CPU checks. Class B.

### 6. Open

Measured 2026-12-28 (desktop i7-11800H, Release, 48 kHz, 128 frames, 20 s): p99.9 56.9 us, inside class B (60 us). Golden files are committed and the bundle is installed. The first run read 143.4 us: the solve
now takes tanh from a table and closes in two Halley steps, and both channels
are solved side by side.
