# ADR-0392: AS Amp and AS Cab get circuit voices and synthesised cabinets

Status: Proposed, 2026-12-27 (Accepted when its PR merges). Travels with the code.
Decision 5 is superseded by ADR-0417 for the heads (`voice` 5 and up); the four voices here keep it.

## Summary
AS Amp played one capture and had no tone controls; AS Cab played one response. AS Amp gains a
`voice` parameter: Capture (as before) or one of four amplifiers computed from their circuits,
with Gain, a real tone stack, Presence, Depth, Master, Sag, Bright, Tight and a gate. AS Cab
gains `cabinet`, `mic` and `position` over responses synthesised in the source, and a low and a
high cut. Both new choices default to what the plug-ins did, so old sessions are unchanged.
Nothing is recorded, downloaded or fitted to a product (ADR-0004, ADR-0011 section 5).

## Decisions
1. **Circuit models before captures.** A capture is one position of the knobs, and shipping one
   needs an amplifier we own; a circuit's controls behave like controls. The capture slot stays.
2. **`voice` and `cabinet` default to the old behaviour, and their absent value is the same.** A
   session keeps insert values as port keys, and a key it lacks stands at the port default
   (ADR-0356 section 11), so an absent value alone would not protect an old mix. The cost: a new
   insert opens on Capture and Own, and the operator chooses. Ids, UIDs and URIs do not change.
   `state_version`: AS Amp 2, AS Cab 3.
3. **Both reconfigure.** A voice has another latency (its oversampler) than a capture. `make_amp()`
   and `make_cab()`, which Tone Match, Drum Match and Neural Tube own, keep the old tables.
4. **The tone stack is the circuit** (`common/dsp/tone_stack.h`; Yeh and Smith, DAFx-06): its three
   controls load each other. The audio path keeps the capacitors' own states, so a moving knob
   does not click. It stands after the first stage in Glass and after the last in the others.
5. **Valves are static curves with first-order ADAA** (ADR-0357's eco path), solved in prepare from
   the published laws: triodes with their grid current, a push-pull pair on its composite load
   line. Four stages solved sample by sample in stereo would not fit a class. Left out: the bias
   shift of a coupling capacitor charging on grid current (blocking).
6. **Always 176 kHz or more inside**: 4x at 44.1 and 48 kHz, 2x above.
7. **Each voice levels itself** in prepare: a fixed chord leaves as loud as it came in with the
   controls at noon. Set B of the tone stack loses about 12 dB more than set C.
8. **A loaded file is kept, not lost**, while a voice or a cabinet of ours plays. It is heard with
   `voice` on Capture or `cabinet` on Own.
9. **Cabinets are loudspeaker models**, as the built-in response is (`cab_builtin.cpp`): box
   resonance, cone break-up, roll-off, two early reflections; then a microphone's response and a
   tilt for its place on the cone. They are ours and drawn from the textbook behaviour of the
   class. They are not measurements of a cabinet and the help says so. All pass 100 Hz to 5 kHz at
   the same average level.

## Not measured
Written without a build. The voices' figures in the comments (distortion against Gain, aliasing of
-44 to -60 dBc at 5 kHz with Gain at 10) come from an offline prototype of the same chain, not from
this code. CPU is not known for any voice; over class E a voice needs an eco mode before it ships
(ADR-0011 section 3.5).

## Follow-ups
The Chime, Razor and Anvil voices; the cabinet as a section of AS Amp; a second microphone with
distance and room; recorded responses of owned cabinets; factory presets once the insert panel's
preset row is wired; new inserts opening on a voice.
