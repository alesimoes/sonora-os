# ADR-0417: classic amplifier heads solved as circuits, and cabinets made of parts

Status: Proposed, 2026-12-27 (Accepted when its PR merges). Travels with the code.
Contract written; nothing compiled, measured or heard.

## Summary
AS Amp gains nine heads, each with its own panel and controls: Razor, Brass, Crown head, Anvil,
Chime, Bulwark, Forge, Ember, Apex. Each is a parts list solved sample by sample (preamp stages,
followers, tone stack, inverter, power valves on a sagging supply, output transformer, feedback,
loudspeaker impedance), and the same list is exported to ngspice as its reference. AS Cab gains
cabinets whose shape, speaker, microphone, place and distance are separate choices, with the
response drawn. Every value is marked sourced, doubtful or assumed. Old sessions do not change.
It supersedes ADR-0392 decision 5 for the heads only.

## Context
The owner asked (2026-12-27) for precise circuits, valves, transformers, speakers and
microphones, a real-looking panel for each head, and all of it installed, not experimental.
ADR-0392's voices are static curves between filters. They stay, because mixes hold them.
Evidence: `brain/research/2026-12-27-classic-heads-circuit-values.md` and
`brain/research/2026-12-27-classic-guitar-heads-and-cabinets.md`; real names stay there.

## Decision

### 1. Heads are choices of `voice`
Appended as 5 to 13; ids, UIDs and URIs stay. AS Amp `state_version` 3, AS Cab 4. New parameters
are appended, and only heads read them. "Crown head" is a voice of its own: the drawing's stack
is not the older Crown's, which stays bit-identical. Switches reconfigure in
`prepare()`; `bright` is a knob of the circuit and moves live.

### 2. A circuit is data
`dsp::CircuitSpec`: parts, nodes, valves, a mark of origin on each value. `CircuitCell` plays any of
them (nodal analysis, trapezoidal rule, bounded Newton). A preamp is cut into cells at the plates;
each cell carries a linear copy of the network it drives, so blocking is kept and only the next
grid's current pulling the previous plate is lost. `load_parts` lets the reference be uncut and
measure that loss.

### 3. The power stage and its loop
`dsp::PowerStage`: push-pull pentodes with grid current, screen resistors, fixed or cathode bias,
Jiles-Atherton transformer, reservoir and rectifier resistance, loudspeaker impedance. Presence,
resonance and focus are parts in the inverter's cell. The loop is solved within the sample, at most
four passes, misses counted.

### 4. What each head has
Parameters are shared: the plain ids are channel 1, `_2` and `_3` the others; `depth` is the
resonance, focus or depth control. A drawn control that the circuit does not read is forbidden.

| Voice | Channels | Controls it reads | Sourced | Assumed |
|---|---|---|---|---|
| razor | 2, shared stack | gain, bright, crunch, master; gain_2, master_2; bass, middle, treble; presence, depth | lead preamp, inverter, power, feedback | supply volts, transformer, part of the rhythm routing |
| brass | 1 | gain, gain_2, cascade, bass, middle, treble, presence | the unmodified amplifier | cascade coupling, volts, transformer |
| crown head | 1 | gain, master, bass, middle, treble, presence | preamp and its volts, feedback | transformer, pentode bias (the drawing is the beam-tetrode export) |
| anvil | 2 whole | both banks of six; mode, rectifier, tubes | nearly all, with volts | transformer |
| chime | 1 | gain, treble, bass, cut, master | all but the next column | master (the original has none), inductances |
| bulwark | 3 | clean bank; gain_2, master_2, gain_3, master_3 on one stack (`_2`); presence, depth, boost, power | make-up only | **every value** |
| forge | 2 | both banks without presence; notch, bright, boost; presence, depth | stages, stacks, power, feedback | routing, transformer; boost parts doubtful |
| ember | 1 | gain, bass, middle, treble, master, power | make-up only | **every value** |
| apex | 3 whole | three banks of six; depth | preamp, inverter, feedback (50 W version) | the 100 W power section |

Apex's values come from a service drawing that carries a proprietary notice. The owner was told of
the notice and decided to use the values as facts about a circuit (2026-12-27). The drawing is not
copied, stored or committed, and no brand enters the product.

### 5. Cabinets are parts
`common/cabinets` is the catalogue the plug-in and the panel both read. `cabinet` gains five shapes
(4x12 slant, straight and oversize, 2x12 combo and closed); `speaker` (matched, or one of six),
`mic` (condenser appended), `position` (two places appended) and `distance` (0 to 30 cm) are
separate. One magnitude function, from published Thiele-Small and response figures, box, cone
geometry and microphone curves, is both drawn and turned into the minimum-phase response. The older
six cabinets keep their sound and ignore speaker and distance. A curve is entered as at most sixteen
points read from a maker's sheet, with source and reading error; no sheet, picture or dense trace is
stored. The heads' makers' own cabinets for Bulwark, Forge and Ember were not found: our choice.

### 6. Proof
The model at 4x against ngspice, on references committed per head:

| Check | Tolerance |
|---|---|
| Operating point, every node | 1 % |
| Small signal, each cell, 20 Hz to 10 kHz | 0.2 dB (0.5 dB in eco) |
| Tone stack, against ngspice and the analytic response | 0.1 dB |
| Whole preamp, uncut reference | 0.5 dB |
| Harmonics 2 to 5 above -60 dBc, three gain settings | 0.5 dB |
| Presence and resonance travel | 0.5 dB; a maker's stated range within 1.5 dB |
| Volts printed on a drawing | 15 %, a looser one with its reason |

This proves the solution of the parts list. It does not prove that a head sounds like the unit; for
Bulwark and Ember nothing can, and the help says their values are ours.

### 7. Panels
A rack's table may name a variant drawn in a file of its own while a choice stands past a step:
`FaceplateHeads.qml` (a front per head over a common shelf) and `FaceplateCabs.qml`.

### 8. CPU
`quality`: standard 4x (default) or eco 2x. Two bit-identical inputs are computed once. Latency
depends on quality and rate only. A head over class E in standard ships with eco as what meets it
(ADR-0011 section 3.5), and the default becomes eco for every head if any needs it.

## Rationale
- One table for player and reference costs a general solver now. Hand-written stages would cost a
  second transcription per head, and an error in it would pass its own test.
- Nine heads as nine files let nine people work without conflicts; the engine is written once.
- Marking origin in the type keeps the help honest later, when nobody remembers what was guessed.

## Consequences
- CPU is the main risk. ADR-0392 rejected per-sample solving of four stages in stereo as over the
  class. Our estimate, not a measurement, is about 300 us a block in stereo at 4x, over the 250 us of
  class E (p99.9, q128), and about half of that in eco. So expect eco to be the default. If eco misses too, this decision returns to the architect: the fallbacks are a
  tabulated solution of each cell's ports, then a mono preamp, never silently fewer parts.
- AS Amp's table grows to 40 parameters, most of them hidden for any one head.
- Changing a switch or a cabinet part restarts the plug-in for a moment.

## Alternatives rejected
- **Curves, filters and shelves, as ADR-0392.** Cheap; no blocking, sag into bias, or loop that
  changes with drive. The owner asked for the circuit.
- **Captures of real heads.** One knob position each, and we own none of the amplifiers.
- **One plug-in per head.** Nine ids, bundles and presets sets; changing amplifier would mean
  replacing an insert and its automation.
- **`crown_rev`, a parameter that defaults to the old circuit.** Every new insert would open on the
  old one, and the parameter would mean nothing on the other thirteen voices.
- **A one-sample delay in the feedback loop.** Simple; unstable or detuned near crossover, where
  presence works.
- **One undivided matrix for the whole amplifier.** Exact; its Newton solve grows with the cube of
  about twelve valve ports.
- **Cabinets as fixed presets.** Fewer choices; the owner asked for each to be explicit.
- **Shipping impulse responses.** Licence, and a file cannot follow a dragged microphone.

## Unverified, and what settles it
| Assumption | Measurement |
|---|---|
| CPU as above | `sonora-dsp-measure`, each head, stereo, both qualities, at the final build |
| Newton converges in 12, the loop in 4 passes | counters over chords at gain 10, every head |
| The cut loses under 0.5 dB | uncut reference, whole preamp |
| 4x is enough at full gain | aliasing at 5 kHz, gain 10, 4x against 16x offline |
| Transformer inductances and supply volts | none published; the researcher keeps looking, until then assumed |
| Reading error of the speaker and microphone curves | a second reader on two curves |
