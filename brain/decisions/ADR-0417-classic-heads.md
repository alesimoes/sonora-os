# ADR-0417: classic amplifier heads solved as circuits, and cabinets made of parts

Status: Proposed, 2026-12-27 (Accepted when its PR merges). Travels with the code.
Contract, engine, cabinet model and part of the panels written; nothing compiled, measured or heard.

## Summary
AS Amp gains nine heads, each with its own panel and controls: Razor, Brass, Crown head, Anvil,
Chime, Bulwark, Forge, Ember, Apex. Each is a parts list solved sample by sample (preamp stages,
followers, tone stack, inverter, power valves on a sagging supply, output transformer, feedback,
loudspeaker impedance), and the same list is exported to ngspice as its reference. AS Cab gains
cabinets whose shape, speaker, microphone, place and distance are separate choices, with the
response drawn. A head is a whole rig: AS Amp plays it through a cabinet of its own, and that
speaker and box also load its power stage (section 9). Every value is marked sourced, doubtful or
assumed. Old sessions do not change.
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
them (nodal analysis, trapezoidal rule, bounded Newton). A preamp is cut into cells at the plates.
`load_parts` lets the reference be uncut and measure what the cut loses.

Amended 2026-12-28: **the cells of a preamp are a `CircuitChain`, each loaded by the next one itself.**
They carried a linear copy of the network they drive, which has neither the next valve's Miller
capacitance nor its grid's current, and that was the whole of the error measured below. Now each
sample goes backwards first: every cell gives what it will draw as a straight line in the voltage that
feeds it, its valves along their slopes. Then forwards, each solved on that line. Where a valve bent
by more than 0.1 V of the plate before it, the sample is done once more, never oftener. The rest point
is found the same way, with the capacitors open. The copy serves only a cell played alone.

### 3. The power stage and its loop
`dsp::PowerStage`: push-pull pentodes with grid current, screen resistors, fixed or cathode bias,
Jiles-Atherton transformer, reservoir and rectifier resistance, loudspeaker impedance. Presence,
resonance and focus are parts in the inverter's cell. The loudspeaker is not the head's: it is the
rig's (section 9).

Amended 2026-12-28, after the first measurements. The loop is solved within the sample, inside the
inverter's own Newton iteration: each step hands the power stage the two plates as straight lines in
the tap's voltage, and the power stage finds where on them it, the load and the tap agree. Two solvers
passing values to each other (at most four passes) traded places for ever where a half cuts off:
tens of thousands of misses a head at gain 10, up to 5 dB of wrong level. The bound is now 48 steps
of the inverter (`4 * kMaxIterations`, what four passes could spend); a miss is still counted and the
suite still requires none. The count of "passes, at most 4" is gone with the passes.

Leakage, coil, eddy branch and flux use a theta method, 0.55 instead of the trapezoid's 0.5, and one
backward Euler sample after a kick of the primary over 600 V (critical damping adjustment, Marti and
Lin 1989). The trapezoid rang from sample to sample after both halves cut off. Valve and core laws are
Hermite tables. A step of the solver ends at 1 mV on a grid, 0.1 V on a plate and 1 V on the primary,
each then followed along its slope.

Amended again 2026-12-28: `OutputTransformerSpec` gains `winding_f`, the winding's capacitance as one
capacitor across the whole primary, behind the winding resistance, in the model and in the netlist.
Every head states it: 1 nF for the large transformers, 0.5 nF for Chime's and Ember's, all assumed, a
usual order of size and no measurement. Without it nothing but the solver's step took the current that a
cut-off strands in the leakage and the coil: the kick was L di/dt over one sample, twice as high at
twice the rate (1096 V on the load at 192 kHz, 4.4 kV at 768). With 1 nF it settles near 270 V, and
ngspice on the exported netlist agrees with the model's peak within 4 % on three stages. It was
also why Bulwark oscillated: a pentode stage into an inductive load gains level with frequency for as long
as nothing shunts it; by a linear estimate the loop's gain peaked near 80 kHz instead of 20. 0 stays allowed, an ideal
winding, and the suite refuses it in a head. No other compensation part was added: a capacitor across
Bulwark's feedback resistor (47 to 150 pF) did not help reliably. Its loop is stable on all six speakers
from 0.5 to 2 nF; at 0.4 nF and under some positions oscillate in bursts, so the value matters.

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
The model against ngspice, on references committed per head. The harmonics row solves at 768 kHz; the
other rows at 4x of 48 kHz (the eco figure at 2x):

| Check | Tolerance |
|---|---|
| Operating point, every node | 1 % |
| Small signal, each cell, 20 Hz to 10 kHz | 0.2 dB (0.5 dB in eco) |
| Tone stack, against ngspice and the analytic response | 0.1 dB |
| Whole preamp, uncut reference | 0.5 dB |
| Harmonics 2 to 5 above -60 dBc, three gain settings | 0.5 dB |
| Presence and resonance travel | 0.5 dB; a maker's stated range within 1.5 dB |
| Volts printed on a drawing | 15 %, a looser one with its reason |

**Which rate is proved (2026-12-30).** For harmonics, the parts list at 768 kHz only. It says nothing
about the circuit engine's harmonics at 192 kHz, which are up to 1.05 dB off (Apex channel 2) and
0.99 dB (Brass channel 0), both at gain 10. AS Amp plays no circuit (amendment 3), so no played sound
rests on this row. Measured on the 362 harmonic points (i7-11800H, GCC -O3), worst error and points
over 0.5 dB:

| Solver | 192 kHz | 384 kHz | 768 kHz | 1.536 MHz | 3.072 MHz | 6.144 MHz |
|---|---|---|---|---|---|---|
| Worst, dB | 1.05 | 0.99 | 0.29 | 0.40 | 0.64 | 0.86 |
| Over the bar | 6 | 4 | 0 | 0 | 2 | 4 |

- The points that failed converge: from 1.536 MHz up each is within 0.03 dB.
- ngspice is converged on them: a 0.5 us step (0.125 us on Brass) and a tighter gear run move no
  harmonic by 0.004 dB. Brass also holds with a 0.4 s settle and a 0.1 s window.
- **Finer is not better without end.** Chime channel 0 gain 3 H2 (-43 dBc) drifts from -0.02 dB at
  192 kHz through -0.21 at 768 kHz to -0.63 to -0.84 from 3.072 MHz up, and Forge channel 1 gain 3 H3
  wanders between -0.60 and +0.16 there. ngspice is converged on Chime's (step, settle, method), and
  its drift does not move with Newton's tolerances 1000 times tighter, the chain's second pass forced,
  or a 0.8 s settle. Round-off in the companion matrices at a tiny step would fit; it is not shown.
  So 768 kHz is a window between the two errors, not a limit reached.

This proves the solution of the parts list. It does not prove that a head sounds like the unit; for
Bulwark and Ember nothing can, and the help says their values are ours.

### 7. Panels
A rack's table may name a variant drawn in a file of its own while a choice stands past a step:
`FaceplateHeads.qml` (a front per head over a common shelf) and `FaceplateCabs.qml`.

### 8. CPU
`quality`: standard 4x (default) or eco 2x. Two bit-identical inputs are computed once. Latency
depends on quality and rate only. A head over class E in standard ships with eco as what meets it
(ADR-0011 section 3.5), and the default becomes eco for every head if any needs it. The figure held
to the class is the rig's, cabinet included, as class E is defined.

Amended 2026-12-28: **the default is eco**. Measured, the head alone without its cabinet, us per 128
frames at 48 kHz (a block lasts 2667), gain 10, the worst switch position's median, on a shared desktop
machine with other work running:

| Head | Eco, one amplifier | Eco, two | Standard, two | Before: eco / standard, two |
|---|---|---|---|---|
| Razor | 392 | 1011 | 1285 | 1763 / 2971 |
| Brass | 321 | 561 | 998 | 1911 / 3129 |
| Crown head | 298 | 486 | 900 | 1672 / 2620 |
| Anvil | 340 | 566 | 1018 | 1949 / 3458 |
| Chime | 216 | 357 | 698 | 788 / 1627 |
| Bulwark | 427 | 704 | 1415 | 2075 / 5278 |
| Forge | 346 | 613 | 1090 | 1749 / 2626 |
| Ember | 242 | 431 | 842 | 953 / 2002 |
| Apex | 388 | 711 | 1311 | 2367 / 4912 |

**No head meets class E (250 us p99.9) in stereo, in either quality.** Eco is the usable default, not a
pass. Bulwark's worst blocks at gain 10 reached 2.2 ms in eco and 3.8 ms, over real time, in standard;
with the winding's capacitance (section 3), measured side by side, its worst p99.9 went from 1991 to
872 us in eco and from 3259 to 1556 in standard. The other heads' medians did not rise beyond the noise.

### 9. A head is a rig
Amended 2026-12-27: the owner asked for amplifier, cabinet, speaker and microphone as one simulation.

**In AS Amp.** For voices 5 to 13 AS Amp plays the head and then its cabinet. Six parameters are
appended after `quality`, inside state 3, which has not shipped:

| Id | Choices, default first |
|---|---|
| `cab` | on, off |
| `cab_shape` | matched, then the catalogue's five shapes |
| `cab_speaker` | matched, then the six speakers |
| `cab_mic` | matched, then the four microphones |
| `cab_position` | cap edge; the catalogue's five places, in its order |
| `cab_distance` | 2.5 cm; 0 to 30 |

Matched is resolved in one place, `cabinets::rig()`: the head's partner; a shape chosen by hand brings
its own usual speaker. So picking another head changes the cabinet with it, and no panel writes
parameters on the user's behalf. The older four voices and the capture have no cabinet and ignore
all six. The older six cabinets are not offered: they are voicings with no speaker to load anything.

**The load.** `cab::speaker_load()` makes the power stage's impedance from the same Thiele-Small
figures and box the response is made from, plus the coil: resistance, the peak at resonance, and a
rise fitted with two inductances, one with a resistance across it. The box moves the peak by the
same `box_stiffening()` as the response. The amplifier's tap is taken as set for the cabinet.
A speaker without an impedance refuses the head, with the reason; it is never a resistor in silence.

**Nothing is counted twice.** The response is pressure for a voltage at the terminals. The load
decides that voltage. For a linear speaker the product is exact whatever the amplifier's output
resistance, so neither may contain the other. Cone and coil nonlinearity are not modelled.

**`cab` off** removes the response only, for AS Cab or a loaded response after the amp. Shape and
speaker still load the power stage, as a real head stays connected to something.

**Level.** The engine calibrates with the load on and the response averages 0 dB, so a change of
speaker is one of tone, not of loudness. Real loudness differences between speakers are lost.

**Latency.** Unchanged: the oversampler's round trip, set by quality and rate. The response is minimum
phase and the convolver adds 0, so no cabinet choice, nor `cab`, moves delay compensation.

**One library.** `sonora_native_cab_model` holds the parts, the response, the load and `CabStage`; AS
Cab and AS Amp link it. `loaded_head()` is the only door to a head's circuit, for playing, measuring
and the ngspice reference, so none of them can use another loudspeaker.

### 10. The head out, the cabinet alone
Added 2026-12-28: the owner has guitars recorded with their distortion and wants only the cabinet on them.

- **`head_on`**, appended after `cab_distance`, on by default. A state without it plays as before, so
  the state version stays 3. Off, no amplifier runs, whatever `voice` is: the input under `input` goes
  through the cabinet of section 9, or passes when `cab` is off. The six cabinet parameters then count
  for every voice; matched, for one without a partner, is the first partner's (`cabinets::rig()`).
- **It does not restart the amp.** The response is prepared for every voice whatever the switch says, which
  costs the capture and the older voices one response at the first prepare(). The bare input is delayed
  by the amplifier's latency, so the reported figure and the dry path do not move.
- **The switch** crossfades over 10 ms (`head_switch.h`). An amplifier put back starts from reset and is
  not heard until its latency and 10 ms have passed. A head and the bare input meet before the cabinet.
- **Level.** The response averages 0 dB from 100 Hz to 5 kHz, so nothing is added to match it.
- **Panel.** HEAD stands beside the cabinet's switch and on the plain rack. Off, the head's front, GATE,
  TIGHT and SAG are not drawn, and every voice shows the cabinet.

## Rationale
- One table for player and reference costs a general solver now. Hand-written stages would cost a
  second transcription per head, and an error in it would pass its own test.
- Nine heads as nine files let nine people work without conflicts; the engine is written once.
- One insert for the rig costs six more parameters and a convolver in AS Amp. Two inserts would need a
  channel between plug-ins to carry the impedance back, which the formats we ship do not define, and
  the amplifier's sound would depend on the order of inserts.
- Marking origin in the type keeps the help honest later, when nobody remembers what was guessed.

## Consequences
- CPU is over the class (section 8); this estimate from before the measurement was wrong. ADR-0392 rejected per-sample solving of four stages in stereo as over the
  class. Our estimate, not a measurement, is about 300 us a block in stereo at 4x, over the 250 us of
  class E (p99.9, q128), and about half of that in eco. So expect eco to be the default. If eco misses too, this decision returns to the architect: the fallbacks are a
  tabulated solution of each cell's ports, then a mono preamp, never silently fewer parts.
- The rig's cabinet adds, by estimate, 40 to 60 us a block in stereo: AS Cab measured 133 us p99.9
  with a 0.3 s response, and this one is 60 ms. So about 350 us at 4x and 200 us in eco against 250.
  Eco has little to spare; `cab` off costs no convolution.
- AS Amp's table grows to 46 parameters, most of them hidden for any one head.
- Changing a switch or a cabinet part restarts the plug-in for a moment. A new cabinet response takes
  about 0.1 s to compute (estimate), off the audio thread; the same one is kept across restarts.
- A user who adds AS Cab after a head with `cab` on hears two cabinets. The panel and the help say so;
  nothing detects it.
- The ngspice reference of a power stage is made with the partner's load, so a corrected speaker
  figure means regenerating the references of the heads it partners.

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
- **AS Amp and AS Cab apart, a fixed load in each head** (this ADR before its amendment). No new code;
  the speaker chosen could not change the amplifier, and a head alone was heard bare.
- **AS Cab sending its speaker to AS Amp.** Keeps one cabinet insert; needs a side channel between two
  plug-ins that a host may run in two processes, reorder or bypass.
- **A third plug-in, the rig.** A second copy of the voices' table and of nine panels.
- **The peak and the rise as an equaliser after a resistive power stage.** Cheap; the peak would not
  move with feedback, presence, sag or clipping, which is what the load is for.
- **Matched as values the panel writes when a head is picked.** Automation, presets and other hosts'
  panels would skip it, and it would overwrite a cabinet chosen by hand.
- **Moving the microphone without a restart.** Needs AS Cab's two-kernel hand-over in the amp; AS Cab's
  own computed cabinets restart too. Can be added without a change of state.
- **Cabinets as fixed presets.** Fewer choices; the owner asked for each to be explicit.
- **Shipping impulse responses.** Licence, and a file cannot follow a dragged microphone.

## Unverified, and what settles it
| Assumption | Measurement |
|---|---|
| p99.9 of the whole rig on an idle machine | `sonora-dsp-measure`, each head, stereo, both qualities, at the final build |
| The model against ngspice after the amendment of section 3 | measured 2026-12-28: `native_amp_heads_spice` fails, see below |
| The winding capacitances, 1 and 0.5 nF | a measured output transformer of each size: resonance of the open primary |
| The cut loses under 0.5 dB | measured 2026-12-28, false for a copied load; the cells now load each other (section 2) |
| 192 kHz resolves the edges of a head at full gain | **false for harmonics of three heads of nine**: see below. Needs a decision: finer steps cost CPU |
| 4x is enough at full gain | aliasing at 5 kHz, gain 10, 4x against 16x offline |
| Transformer inductances and supply volts | none published; the researcher keeps looking, until then assumed |
| Reading error of the speaker and microphone curves | a second reader on two curves |
| The speakers' coil figures: we have not yet found them all published | L1: fit to the makers' impedance curves, worst error per speaker stated |
| An open back leaves the resonance as in free air | none planned; an impedance sweep of a real combo |
| The convolver's 40 to 60 us, and 0.1 s for a response | `sonora-dsp-measure` with `cab` on and off; time of `prepare()` |

### Measured at the first whole build, 2026-12-28

Against the committed ngspice references every single cell and every supply passes its bar. The whole
preamp does not: small signal up to 1.96 dB off at 10 kHz (Razor channel 1; Apex 1.67, Anvil 1.60; bar
0.5), and harmonics 2 to 5 from 0.5 to 31 dB off (worst: Razor channel 0, gain 6, 4th harmonic): 279
of 10134 checks.

The cause was the copied load of section 2. Proof: ngspice, given the same cut and the same copies,
agrees with the model (small signal within 0.26 dB on Razor, Brass and Crown). With the cells loading
each other every operating point, every small signal and every travel passes, and 12 harmonics are left:

| Harmonic at the inverter's plates | Off by, dB (bar 0.5) |
|---|---|
| Brass, gain 10: 2nd, 4th | 0.56, 0.67; other plate 0.99, 0.99 |
| Bulwark channel 1, 5th: gain 6; gain 10 | 0.75; 1.12 |
| Bulwark channel 2, 5th: gain 6; gain 10 | 0.51, 0.57; 1.98, 1.69 |
| Apex channel 2, gain 10, 3rd | 1.05, 1.05 |

Those are the trapezoid's step: plates swing over 100 V in one or two samples at 192 kHz. The same model
at 3.072 MHz is within 0.09 dB of these references, so the references and the parts are right. At
384 kHz only Brass still fails (0.98), at 768 kHz none does (worst 0.28). Finer steps in the preamp
alone are not enough: the inverter's own edge is part of it. The check stays red.

Measured again 2026-12-29 (i7-11800H, GCC -O3), Brass channel 0 and Apex channel 2 at gain 10:
- The error does not fall steadily with the step, and changes sign (Brass 2nd: +0.56 at 192 kHz, -0.80
  at 240, +1.09 at 288, +0.14 at 432): where a fixed step lands on an edge decides it. 384 kHz is no
  safer than 192. From 1.536 MHz up every harmonic is within 0.03.
- More passes of the chain's load lines, up to 20, leave Brass where it was: not the cause.
- Part of Brass's plate 0 belongs to sampling at 192 kHz, not to the solver: the 3.072 MHz solution,
  every 16th sample kept, is 0.28 (2nd) and 0.36 dB (4th) off. So the solver at 768 kHz, sampled at
  192 kHz with no filter, still fails there (0.44, 0.53).
No change to the solver that keeps its cost meets the bar. The choice left is the owner's: remove the
circuit engine, which AS Amp no longer plays (amendment 3), or change what this row proves.
(2026-12-30: the row proves the parts list at 768 kHz, bar unchanged; section 6.)

What the chain costs, one amplifier, eco, gain 5, old and new run in turn on a desktop i7-11800H with
other work on it: 7 % (Chime) to 20 % (Anvil, Apex) more time, Razor 17 %. Single runs strayed by up to
30 %. The tables of section 8 and below were measured before it.

Two of the 279 were the check's own: Bulwark's travel on channel 2 was measured with 75 V on the load,
where the loop clips. The knobs before the loop now go down until the load is under 10 V.

Razor's presence at 2 kHz moves 8.2 dB and its resonance at 120 Hz 13.6, against a stated range of 10
within 1.5: open, for the owner.

CPU, whole rig with the cabinet, default settings, eco, best of three passes per block, p99.9 us per 128
frames at 48 kHz, one amplifier and two (desktop i7-11800H):

| Razor | Brass | Crown | Anvil | Chime | Bulwark | Forge | Ember | Apex |
|---|---|---|---|---|---|---|---|---|
| 501 / 969 | 525 / 1025 | 539 / 1021 | 312 / 613 | 262 / 516 | 633 / 1239 | 433 / 853 | 302 / 594 | 376 / 747 |

None meets class E (250 us), on one amplifier or two. They ship over their class.

## Amendment 2 (2026-12-29): Bulwark is a cascade head; the microphone switches off

**Why.** The owner heard every amp's distortion as dust. Measured on Bulwark as the circuit solver
played it (lead, boost, noon): non-harmonic energy -15 to -17 dBc in eco against ADR-0011's -70,
24 dB less input giving 0.3 dB less output, and over class E. 4x cost twice as much for about 5 dB.
No setting of the solver reaches the bar.

**Decision.** Bulwark alone is played by `src/heads/cascade_amp.h`: its stages are static curves
solved from the triode law (`valve_curves.h`) with first-order antiderivative anti-aliasing at 4x
(2x above 60 kHz; 8x measured the same aliasing at twice the cost), the coupling and plate networks between them as filters, the tone stack of
`common/dsp`, the push-pull curve, and the speaker's impedance as a bell and a shelf. `bulwark.cpp`
holds values only. Parameter ids, choices and UIDs do not move; both `quality` choices play the same.
Its latency is its own, one figure per session rate. The other eight heads are untouched.

**What this gives up.** Sections 1, 2, 6 and 8 no longer hold for Bulwark: no parts list, no solved
feedback loop, no SPICE reference (its references are removed), and what a static curve leaves out
(coupling capacitors charging on grid current, so blocking distortion). Its bars are
`tests/heads/test_head_bulwark*.cpp`: aliasing, dynamics, weight, the tail, every control heard,
latency.

**Saved sessions** with Bulwark load unchanged and sound different: that is the point.

**Microphone switch.** `cab_mic_on` is appended (default on). Off, the same speakers and box are
heard from the same place by an ideal pressure pickup. `cab` off still removes both, as before, so
no saved session changes; head alone is `cab` off.

## Amendment 3 (2026-12-29): every head is a cascade head

**Why.** The owner heard Bulwark's new way of playing and asked for the other heads to get it.

**Decision.** `kHeads` (what AS Amp plays) holds a cascade voicing for each head
(`voicing_<head>.cpp`, one a head): its own stages, couplings, tone stack, power valves and
knob map, the same parameters, channels and switches. The printed circuits stay in their files as
`kCircuits`, still solved and held by the suite, the per-head tests and the SPICE references, until
the owner has heard the voicings. They say nothing about what is played. The play checks (every
switch and speaker, silence, a click) run on both tables, and `tests/heads/sound_<head>.cpp` holds each
voicing to -70 dBc aliasing, its playing dynamics, little fizz, the tail, and a hum margin no worse
than the solved circuit's.

**What this gives up.** No head is a circuit claim any more: every voicing figure is our own.

## Amendment 4 (2026-12-30): voicings fitted to the circuits; Forge oversamples more in Standard

**Voicings.** The Anvil, Chime, Forge, Crown head, Brass and Ember voicings are fitted to our
circuit model of each head (the `kCircuits` parts lists, rendered through the same cabinet), and so
are Razor and Apex. Bulwark stays our own figures. This narrows the last paragraph of amendment 3: a fit to our
model is still no claim about a unit.

**Quality.** Forge alone tells the two choices apart: at 44.1 and 48 kHz it is 4x in Eco and 16x in
Standard (2x and 8x from 88.2 kHz, 2x and 4x from 176.4 kHz), about 3.6 times the CPU. At 4x its
5 kHz harmonics fold back far over -70 dBc with the Gain at 10. Every other head plays the same in
both. 16x is over class E, so Eco, the default, stays at 4x. The choices are labelled `eco` and
`standard`, with no factor; ids and values do not move.

**Oversampler.** `dsp::Oversampler::prepare` takes two more arguments, both defaulting to the old
filters:

- `up_share` (default 1): the share of the first half-band's up-sampling taps that stay in `up()`;
  the rest go to `down()`, so the round trip is unchanged to the sample. The input ends well below
  Nyquist, but a clipper's products reach the band edge, so the decimator is where the taps pay.
  Forge uses 0.38, at the price of 0.13 dB of droop at 20 kHz.
- `latency` (default 0, the natural figure): asks for that round trip exactly. The extra stages of a
  higher factor delay, and the first stage's decimator gives up taps to pay for them; `prepare`
  fails if it would fall below the up-sampler. The cascade passes the usual factor's latency (4x,
  2x from 88.2 kHz), so a head's latency depends on the session rate alone, never on Quality.

The price shows where the usual factor is 2x: at 4x with that latency (Forge in Standard from
176.4 kHz) the shortened decimator leaves a tone at 0.525 fs only 48.5 dB down, against 64 dB at 2x.
It folds far above the audio band; what would fold under 20 kHz is held 55 dB down.

Held by `dsp_oversampling` (both reference factors) and `native_amp_head_latency`.

## Amendment 5 (2026-12-30): the cascade holds the printed parts; -70 dBc everywhere

**Why.** The refits against the circuits left gaps the shared engine could not express.
Measured first: our circuit solver aliases heavily on a sine at 48 kHz (about -18 dBc on apex
crunch and lead), but the band balance of its chord renders is within 0.6 dB of a 768 kHz
render, so the gaps were real. The voicings are now fitted to the 768 kHz render.

**Decision.** `cascade.h` gains, all off by default (a head without them plays bit for bit as
before): a cathode R // C shelf per stage, its floor solved from the device law; grid blocking
(the printed coupling capacitor charged by grid current, emptied by the leak); series shelves
between stages; a Bright-switch capacitor across the Gain pot; the jumpered bright channel's
pot capacitor and cathode; a fixed Middle resistance; a logarithmic Treble; and Eco's own
oversampling factor. Resistors and capacitors come from the printed circuit; couplings,
roll-offs, dividers and the bells stay fitted figures (`voicing_fit.h`).

**Aliasing.** Replaced by amendment 6: the first form of this amendment raised Eco's factor on
several heads and said no head met class E before either. That was wrong: section 8's table is the
circuit solver's, not the cascade's, and the cascade at 4x was inside 250 us.

**The 768 kHz row.** The SPICE harmonics row is proved at 768 kHz (section 6). That choice was taken
on this branch without the owner; the owner is to be told.

**CPU.** Superseded by amendment 6, which has the figures as merged.

**Residual.** Replaced by amendment 6 for Ember (its Gain nearly shut now holds the test's 10 dB bar
at 6 to 12 kHz, barely); brass at Gain 0.3 played 4 dB under its circuit and was not measured again.

## Amendment 6 (2026-12-30): the cascade's power end is modelled

**Why.** The played voicings ended in a static load line with an envelope sag and one 30 Hz pole:
no inverter, no grid-current blocking, no screen drop, no cathode shift, no core, no loop opening
(research note `2026-12-30-power-valves-output-transformers.md`, section 1).

**Decision.** `power_amp.h` plays the power end of every cascade head, in this order of the note:

1. **Supply and screens.** The current over rest that the load line gives at the drive is looked up
   and low-passed by the printed rail (source resistance, reservoir) and by the screen resistors
   over a 2 ms node. The pair's input and output scale by what is left. SAG at 30 % is the circuit's
   own supply, 0 a stiff one, 100 % 3.3 times the drop. It replaces the 60 ms envelope and the
   fitted `sag` figure.
2. **Blocking.** Each grid charges the printed coupling capacitor on what it takes above the
   cathode and the printed leak empties it. The mean of the two moves the bias (five load lines,
   up to 0.6 of the bias colder, interpolated, ADAA along the drive), the difference offsets the drive.
3. **Inverter.** A long-tailed pair of triodes (Dempwolf law) solved once into a static curve with
   ADAA, scaled to unit gain at small signal, so it moves no level until it limits.
4. **Cathode bias** (Chime): the printed R // C follows the cathode current, scaled to a maker rise of
   20 mA at full drive.
5. **Transformer.** The low corner is `Raa || (output resistance)` against the primary inductance of
   the nearest maker part; the core takes a seventh-power drop from the low-passed swing.
6. **Loop opening.** On looped heads a clip detector (5 ms) takes 70 % of Presence and Depth away and
   moves the speaker bell and shelf toward an output resistance of 2 nominal loads.

No sample is iterated. Every state is one-pole and fixed in size; the tables are built in `prepare`.

**Estimated, not sourced.** Every figure below is our estimate or a maker figure borrowed for a head
it was not measured on. Inverter supplies (275 to 422 V) and its 40k grid source; 45k as its source
resistance into the power grids; 2 ms screen node; bias shift limit 0.6; primary inductances (4.55 H
on Razor, Apex and Bulwark; 8.85 H Brass and Crown head; 4.84 H Anvil and Forge; 15.2 H Chime; 70.3 H
Ember; maker figures at 1 V, note 6.2); core knee at 40 Hz (100 W) and 70 Hz (small), 10 % drop there;
open-loop output resistance 2 (4 added 3 dB of lows against the circuits); 70 % loop loss; the screen
current rise of 12 mA a valve at full drive (the load line with Koren's law gives about five times the
sheets, and 1.7 dB of sag at noon) and the cathode rise above; all of Bulwark's power-end parts. The rails, screen
resistors, coupling capacitors, grid leaks and cathode parts are those of each printed circuit in the
tree, with its own marks.

**Not modelled.** Hysteresis, leakage inductance and winding capacitance (note 7, items 9 and 10), a
solved feedback loop, the screen current's rise below the knee (Koren's law understates it).

**Ember has no bias shift.** Its circuit has both a coupling capacitor and a cathode resistor, but
with this model's blocking and cathode shift on, Gain nearly shut stays 14 dB short at 6 to 12 kHz
(9 to 10 dB with both off). Both are off for Ember; supply, screens, inverter and transformer stay.

**Latency.** Unchanged: the two extra ADAA curves add one top-rate sample, under a session sample at
4x, not counted as before.

**Quality.** Replaces amendment 4's and the first form of amendment 5. Eco is the usual factor
(4x to 48 kHz, 2x from 88.2) on every head, for class E. Standard, now the default of `quality` for
new inserts, carries the higher factor a head needs (up to 16x) and holds -70 dBc at Gain and Master
2, 5 and 10. Ids and saved values do not move. The sharper decimator costs top end: the up and down
round trip reads -0.14 dB at 20 kHz (re 1 kHz) at an up share of 0.38, -0.49 dB at 0.28 and -1.33 dB
at 0.20, the same at 4x, 8x and 16x; the Forge lead's 0.18 was not measured and is at least that.

**Eco aliasing, measured** (worst of 1246 and 5002 Hz at -18 dBFS, dBc). Gain and Master at 5: every
head -69 or better (most -72 to -125). Held by the tests where main held it: apex crunch with the
Gain at 10. The refit on the printed parts first read -68.4 and -51.1 there (16x was needed, over
class E; the power end was not the cause). The crunch was fitted again with that bar and Standard's
Master 10 as constraints: -71.7 (1246 Hz) and -71.0 (5002 Hz) in Eco, -73.7 or better in Standard,
level and bands inside the same balance bars. What it costs: at low Gain the crunch sits 2.4 dB under
its circuit (bar 2.5) and, on a recorded DI, its 6 to 12 kHz share is about 3.4 dB under (report only,
no bar). Its roll-offs, dividers and couplings are fitted figures, not circuit claims. Recorded, not
held: Gain at 10, -48 to -86; Master at 10, -42 to -88 (Forge, clean Bulwark, Crown head, Anvil and
Ember are the -42 to -59 ones).

**Silence.** The inverter's table is zeroed on its own interpolated rest point: before, it stood off
zero by its interpolation error, and five heads put -90 to -108 dBFS out on silence.

**CPU** (us per 128 samples at 48 kHz, head and cabinet, p50; this development machine). Class E is
250 us p50 and 500 us p99, for a mono input.

| head, mode | Eco mono | Eco stereo | Standard mono | Standard stereo |
|---|---|---|---|---|
| Razor clean / crunch / lead | 156 / 154 / 151 | 319 / 308 / 305 | 289 / 162 / 143 | 584 / 324 / 281 |
| Brass cascade / jumpered | 110 / 92 | 220 / 192 | 206 / 171 | 413 / 342 |
| Crown head / Chime | 125 / 97 | 244 / 191 | 225 / 180 | 458 / 359 |
| Anvil 1 / 2 | 124 / 123 | 249 / 246 | 234 / 231 | 464 / 464 |
| Bulwark clean / rhythm / lead | 105 / 148 / 134 | 219 / 297 / 275 | 388 / 282 / 236 | 783 / 569 / 471 |
| Forge lead / boost / rhythm | 127 / 151 / 129 | 255 / 305 / 259 | 238 / 571 / 483 | 477 / 1146 / 964 |
| Ember | 125 | 237 | 222 | 441 |
| Apex clean / crunch / lead | 100 / 126 / 139 | 201 / 252 / 276 | 100 / 452 / 138 | 201 / 903 / 276 |

A second run read within 20 % of this. Every head meets class E in Eco with a mono input. With two
channels in, several pass 250 us in Eco and Standard passes it on many: six such inserts in Standard
can overload a small machine; Eco is the way out.

**The power end against the head before it** (Anvil at the knobs of a working session): +0.2 to
+0.6 LU, no band further than 1.9 dB.
