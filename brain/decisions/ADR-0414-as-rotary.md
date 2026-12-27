# ADR-0414: AS Rotary, a rotating speaker

Status: Accepted (dsp-engineer, 2026-12-27). Written without a build: the C++
is not compiled or measured yet; section 7 lists what is open.

## Summary

- 1: `rotary` (AS Rotary) folds the input to mono and splits it at 800 Hz
  into a horn and a drum rotor.
- 2: Speeds slow, fast and brake; horn about 48/400 rpm, drum about 40/340;
  each motor approaches its target exponentially, faster up than down.
- 3: Each microphone hears a delay, a level and (horn) a top cut that follow
  the cosine of the rotor's angle.
- 4: Mono-safe by construction: L = m + w s, R = m - w s.
- 5: No drive stage, no reported latency.
- 6: The criteria, each a check in `dsp_rotary`.
- 7: Open: compile, goldens, CPU; the bundles are EXPERIMENTAL until then.

## Context

Section 8 of `brain/research/2026-12-27-reference-gear-per-plugin.md` lists a
rotating speaker as a classic piece we lack (organ, guitar, vocals): split at
800 Hz, two rotors with their own speeds.

## 1. Signal path

Input, mono sum, fourth-order Linkwitz-Riley split at 800 Hz
(`sonora::dsp::LrBank`), horn above and drum below, three microphones, Mix
against each channel's own dry input, Output.

## 2. Motors

`v += (target - v) k`, per sample. Time constants at Ramp 100 %: horn 0.35 s
up and 0.55 s down, drum 1.8 s and 2.2 s. These are our choice, to published
descriptions, not measurements; Ramp (25 to 400 %) scales them. The rotors
turn against each other.

## 3. Rotor model

The far-field form of a rotating source (Smith, Serafin, Abel, Berners,
DAFx-02; Herrera, Hanson, Abel, AES 127, 2009): delay
`r/c (1 - cos(angle))` read with third-order Lagrange interpolation, gain
`1 - a (1 - cos)/2`, and for the horn a 4 kHz one-pole low-pass mixed in as it
faces away. Horn radius 0.18 m, so the fast horn swings pitch by about 2.2 %;
drum effective radius 0.07 m. Mic distance scales level and top, not Doppler.
Rejected: a modelled cabinet with reflections (more CPU, nothing to measure it
against); a chorus with two LFOs (no coupled level and pitch, no motors).

## 4. Microphones

Front at 0 degrees, two at plus and minus 90. `m` is the front one and `s`
half the difference of the sides; Mic width is `w`. `(L + R) / 2 = m` exactly,
so a mono fold never combs the two sides against each other. A mono instance
is `m`. Mixing below 100 % combs the dry against the wet, as any such effect
does.

## 5. Left out

A tube drive: AS Tube or AS Saturator in front does it, and it would bring an
aliasing bar to an otherwise linear unit. The wet path's short delay is the
effect, so latency is 0 and bypass is the input.

## 6. Criteria (`dsp_rotary`)

Mix 0 bit-exact; mono fold equals width 0 within 1e-6; rotor rates heard
within 5 %; fast Doppler at 3 kHz within 15 % of `2 pi f r / c`; the motors'
times and brake; block-size independence; no heap call in `process()`. The
quality suite adds latency, non-finite, reset, denormals, zipper, golden.

## 7. Open

Not compiled or run. No golden files. CPU unmeasured (declared class A). The
bundles are `EXPERIMENTAL` (built, not installed) until CPU is benched and
goldens are committed. Speeds and motor times are not validated against
hardware.
