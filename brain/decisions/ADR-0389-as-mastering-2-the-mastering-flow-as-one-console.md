# ADR-0389: AS Mastering 2, the mastering flow as one console

Status: Accepted for implementation (dsp-engineer, 2026-12-27; plan
`planning/plans/native-mastering-v2.md`, whose architect sign-off is still
pending). Built and measured 2026-12-28: section 9.

## Summary

- §1: `org.sonora.mastering2` ("AS Mastering") is one insert with fourteen
  stages in a mastering engineer's order. `org.sonora.mastering` keeps its id
  and loads as before.
- §2: A stage is one of our processors behind `mastering2::Stage`: its own
  bypass with the latency kept, its own meters, optional level matching. A
  stopped stage costs its delay line.
- §3: The table is generated from routes, each taking unit, range and choices
  from the hosted processor. Ids append-only. Only `quality` re-activates.
- §4: Profile and reasons: schema 1 JSON in the processor's state data. Codes
  and figures, no sentences.
- §5: The chain runs on a fixed hop, so the output does not depend on the
  host's block size. Latency is hop + sum of the stages, whatever is on.
- §6: A/B, delta and check are ignored when `Transport::offline` is true.
- §7: Low end: a leveller toward the song's own slope, a bell on each kick or
  tom, harmonics by Chebyshev polynomials. No boost under 40 Hz.
- §8: Limiter: the lows give way first, up to a set amount, then the existing
  look-ahead limiter and true-peak guard hold the ceiling.
- §9: CPU budget class D, 1.5 x D with everything on. Measured, installed.
- §10: The Master button: the engine renders the mix before the insert, a
  separate program measures and applies written rules, the settings go in as
  one gesture. Manual stages are not written. It has its own Undo.
- §11: Stage 11 holds back widening that takes a band under correlation 0.25.
- §12: Report beside the session, the MP3 peak, and who owns loudness.
- §13: The faceplate: fourteen tiles, one open stage, a deck always in view.

## Context

The owner rejected a console of a few fixed sections: a mastering plug-in must
follow the whole mastering flow, with every control reachable and explained.
ADR-0046 already builds a chain from our own processors; this extends the idea
to the whole flow and makes the stage a seam.

## Decision

### 1. The stages

1 input, 2 analysis, 3 corrective EQ, 4 de-ess, 5 low end, 6 tonal EQ, 7 glue,
8 multiband, 9 colour, 10 transient, 11 image, 12 clip, 13 limiter, 14 output.
The order is fixed. A new console has 1, 2, 13 and 14 on and changes nothing
under the ceiling. Stages 2 and 14 have no processor: they measure, and stage
14 also holds the destination and the listening checks.

### 2. The stage seam

`Stage` (`sonora/mastering2/stage.h`) owns a `Processor` handed to its
constructor. Bypass crossfades over 10 ms against the dry signal delayed by the
processor's latency. A bypassed stage stops its processor; switched on, it
starts from `reset()` and runs unheard for its latency plus 50 ms before it is
faded in. `set_level_match` holds the K-weighted loudness of the output at the
input's over 3 s, within 12 dB; stage 7 uses it (`s07_auto`).

### 3. The parameter table

`src/routes.cpp` lists `{id, name, stage, parameter of the processor}`. The
console's `ParamInfo` is the processor's with the id, name and default
replaced, so a range cannot differ from what the stage accepts. Ids are
`sNN_...`; each stage has `sNN_on` and `sNN_manual` (the Master run leaves a
manual stage alone).

The four macros are offsets on route parameters, never hidden processing. A
macro away from 0 keeps its stage running even when the stage is off; the
stage is then sent neutral values, so only the macro is heard.

The Tube EQ marks its three frequency selectors `reconfigures` although it
retunes live. The console sends them and moves the low boost by 0.001 dB, which
makes it retune. To be removed when the processor's own table is corrected
(plan `native-dynamics-tube-eq-review`, 5.4).

### 4. Profile and reasons

`Profile` holds what no parameter holds: loudness and peak as measured, the
low-end corridor per leveller band, kick and tom fundamentals, resonances, and
a reason per stage (a code and its figures). It is read and written on control
threads; the audio thread sees only the corridor, through atomics. The same
text is a file slot ("profile"), which is how the interface hands it over.

### 5. Hop, latency, determinism

Audio is collected into hops of 128 samples (256 from 88.2 kHz, 512 from
176.4 kHz) and the chain always runs on a whole hop, as ADR-0333 section 1.
Parameters are taken at the hop's end. So the same input and events give the
same samples for any block size. The latency is hop + the sum over the stages,
bypassed or not; it changes only with `quality`:
- live: 2x oversampling in stages 9 and 12, minimum-phase multiband;
- high: 4x, and the linear-phase multiband (1024 samples at 48 kHz).

### 6. Auditions

Stage 14 plays the console's input delayed by the latency and brought to the
output's short-term loudness (`ab`), the difference of the two (`delta`), or
the output through a mono or phone filter (`check`: mono sum, fourth-order
high-pass at 400 Hz, low-pass at 9 kHz). `Transport::offline`, added to the SDK
here and set by the host for a bounce, turns all three off, so an audition left
on is never printed. They are also switched off when a session opens. The raised input of an A/B may pass
0 dBFS.

The console never dithers: `dither` is the preset it hands to the bounce, which
owns dither and normalisation (ADR-0318).

### 7. Low end

One processor, `src/low_end.*`, with 10 ms of look-ahead; AS Bass Mono is its
last block.
- **Leveller.** Eight bells, 40 to 250 Hz, Q 3. Each band's power is averaged
  over 3 s and paused during hits. The target is the straight line, in dB
  against log frequency, through the eight levels, or the profile's corridor.
  The deviation past 0.25 dB is corrected, within 4 dB. The bells overlap, so
  their gains are solved through the interaction matrix (V. Välimäki, J. Liski,
  "Accurate Cascade Graphic Equalizer", IEEE Signal Processing Letters 24(2),
  2017). A band 12 dB or more under the line holds no note and is not raised.
- **Hit weight.** An onset is the 40-180 Hz energy over 4 ms standing 5 dB over
  its 120 ms average (energy novelty: J. P. Bello et al., "A Tutorial on Onset
  Detection in Music Signals", IEEE Trans. Speech and Audio Processing 13(5),
  2005). One bell, Q 1.6, at the centroid of the bands that rose, opens in 3 ms
  and closes with the hit.
- **Harmonics.** The mono 40-100 Hz band, normalised by its envelope, through
  the Chebyshev polynomials T2 and T3 (D. Arfib, JAES 27(10), 1979), band-passed
  80 to 300 Hz (E. Larsen, R. M. Aarts, "Audio Bandwidth Extension", 2004). A
  third-order polynomial triples the band, and the input is band-limited at
  100 Hz, so nothing reaches Nyquist and no oversampling is needed: the plan's
  ADAA at 4x is dropped and the aliasing is a test.
- **Boost floor.** No boost under 40 Hz, full from 60 Hz; the hit bell's skirt
  is taken back by a low shelf at 46 Hz.

A bass note with a hard attack counts as a hit. Separating them needs the
tracks, or a separation this project keeps off the audio thread.

### 8. Two-band limiter

`src/two_band_limiter.*`. The band under 120 Hz is a fourth-order
Linkwitz-Riley low-pass; the rest is the delayed input minus it (S. P.
Lipshitz, J. Vanderkooy, "A Family of Linear-Phase Crossover Networks of High
Slope Derived by Time Delay", JAES 31(1/2), 1983), so the two add up to the
input exactly. On a peak the low band gives way first, by at most `s13_low_first`
(0 to 6 dB, 3 by default); what is left goes to `LookaheadLimiter` and
`TruePeakGuard`, unchanged, which hold the ceiling as they do in AS Limiter.
0 dB is AS Limiter with a longer delay. The release lengthens up to four times
while the reduction is sustained and returns to the set value for single peaks.

An offline prototype (one release, sample peaks) with a kick 4 dB over the
ceiling and a 1 kHz tone: the tone moves 1.4 dB, against 3.9 dB with one band,
8.8 dB less. At 5 dB over the difference is 6.4 dB, so the plan's 6 dB holds up
to about there with 3 dB on `s13_low_first`. The built limiter has not been
measured.

### 9. Budget and status

Class D (400 us p99.9, 800 us max per 128 samples) with the stages a Master run
typically turns on, 1.5 x D with everything on. Measured 2026-12-28
(desktop i7-11800H, Release, 48 kHz, 128 frames, 20 s), p99.9: 218 us typical, 283 with every stage
live, 384 in the high quality. Installed.

This was written with no compiler run, by instruction. Before it can merge:
build it, run `ctest -R native_mastering2`, render the golden files with
`sonora-dsp-measure --processor mastering2` and its regenerate option, and
measure the CPU.

### 10. The Master button

1. `mix.bounce before=<insert>` renders the main mix as it enters that insert
   of the Master (capability `mix.bounce.before_insert`), float and undithered.
2. `sonora-analyze master2` measures it, decides (`decide()`: thresholds in one
   table, the same figures always give the same plan) and renders the song
   through a real console, up to six times, until the loudness is within
   0.2 LU. No model, no learned weights.
3. The interface applies the report as one gesture, so the engine gets one
   `SetInsertParams`. A stage marked manual is not written, also when it was
   taken over while the analysis ran.

Every stage carries at least one reason with its figures, also "nothing to do".
What is better fixed in the mix is listed apart and never compensated.

Plug-in values are mix state, outside Edit > Undo (ADR-0009, `operations.h`),
so the console keeps its own Undo of the last press rather than widening what
the shared undo covers. Moving a control or the switch of a stage on the
faceplate marks the stage manual; automation does not.

### 11. The correlation floor

Stage 11 is AS Imager behind a guard: per band, the side may not exceed what
gives a correlation of 0.25 (aimed above the promised 0.2 because the average is
0.3 s long). Only widening is held back: a mix that is wide already is left as
it is and reported under "fix in the mix".

### 12. Report, codec, loudness

Each press writes the report and the profile to the session's `Mastering`
folder. The report has the true peak of the master through our own MP3 encoder
at 320 kbit/s, where the build has one. It is a figure: hearing the encoded
sound is not built.

`master_loudness_owner()` names the console the owner of loudness once its
limiter drives, with its destination's figures, so the Bounce window opens with
Normalise off. Handing the format, depth and dither to that window is not built.

### 13. The faceplate

`FaceplateMastering2.qml`, 900 x 460. Its layout is a table
(`FaceMastering2.js`) and every parameter is on it, so nothing is left in the
generic list. Without the controller (a build with no analyser) the button is
hidden and the stages are set by hand.

## Consequences

- A better de-esser, compressor or Tube EQ replaces a stage by changing its
  route list and factory.
- The default insert has latency (the limiter's look-ahead and the hop), unlike
  the rest of the suite's zero-latency defaults: a mastering limiter that holds
  a true peak needs it.
- Not decided here and still to do: the bounce preset of a destination, hearing
  the codec, mid/side EQ, the resonance tamer, three-band transients, the
  colour choice.
