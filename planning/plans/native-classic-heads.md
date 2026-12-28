# Plan: native.classic_heads - nine classic heads in AS Amp, cabinets made of parts in AS Cab

Status: approved
Written by: researcher, rewritten by architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-27
Decision: `brain/decisions/ADR-0417-classic-heads.md`. Values: `brain/research/2026-12-27-classic-heads-circuit-values.md`
("the note"). Drawings: `docs/design/classic-heads/`. Branch: `feat/classic-heads`, from `integration/2026-12-27`.

## 1. Goal and user experience  (architect)
In AS Amp the user picks a head; the panel becomes that head's own, with its channels and switches,
and every control drawn does what the circuit's does. The head is heard through its cabinet at once: the
same editor shows that cabinet, and its shape, speaker, microphone, place and distance can be changed or
the cabinet switched off. The speaker and box chosen also change how the amplifier behaves. In AS Cab the user picks shape, speaker,
microphone, place and distance, each on its own; sees the front with its speakers, what the speaker
is, and the response of what is playing; and may drag the microphone.

| Voice | Basis (provenance only) | Matched cabinet |
|---|---|---|
| razor | 120 W 6L6 high gain | 4x12 slant, broad 75 (our choice) |
| brass | 1959 with the cascade modification | 4x12 straight, warm 25 |
| crown head | 2203 | 4x12 slant, broad 75 |
| anvil | two-channel rectifier head, 1993 | 4x12 oversize, forward 60 |
| chime | 30 W EL84 top boost | 2x12 combo, bell 15 |
| bulwark | VHT Ultra Lead type | 4x12 straight, forward 60 (our choice) |
| forge | Rivera Knucklehead type, 1993 rev 3 | 4x12 slant, solid 100 (our choice) |
| ember | Orange small signature head | 2x12 closed, forward 60 (our choice) |
| apex | EVH 5150 III type | 4x12 straight, tight 20 |

Precision (owner, 2026-12-27; binding on every head slice):
- Solved as a circuit from its parts: every stage, follower, tone stack, inverter, power valves with
  sag, output transformer, feedback with presence and depth, loudspeaker load. No curve or filter
  stands for a part.
- Every value is `sourced()`, `doubtful()` or `assumed()`, and a sourced one is in the note.
- Every stage and the tone stack is compared with ngspice within ADR-0417 section 6.

Out of scope: captures or impulse responses of real gear, a second microphone, room, effects loops,
a cabinet for the older voices or the capture, any claim about what was used on a record.
Acceptance: each head and each cabinet part is selectable; a session saved before renders the same,
sample for sample; no brand, model or artist name in code, strings, assets, presets or help.

## 2. Design  (visual-designer)
Done, in `docs/design/classic-heads/`. Where it and the contract differ, the contract wins:

| Design says | Build |
|---|---|
| Spike, Anchor, Vector | Bulwark, Forge, Apex |
| `rhythm_*`, `clean_*`, `volume2`, `resonance`, `power_mode` | the ids of ADR-0417 section 4: plain is channel 1, `_2`, `_3`; `depth`; `power` |
| `channel` 0-1 | choices 1, 2, 3; a head shows its own count |
| `crown_rev` under the strip | none: Crown head is a voice |
| Normalise, and depth or bright, on the strip of heads without them | not drawn: the head does not read them |
| Ember with one Tone knob | bass, middle, treble: the signature head has them |
| Bulwark with two channels | three; rhythm and lead share a stack |
| Apex with two channels on one stack | three whole banks and one resonance |
| "6L6 / EL34" on the rear | BEAM / PENTODE, as the parameter |
| 4x12 Thick, 1x12 Block, Focus 60 | not built; 2x12 closed instead |
| places at 0, .26, .46, .66, .86 | the catalogue's radii |
| distance 0 by default | 2.5 cm: only the new shapes read it |
| the partner cabinet as words on the shelf | the cabinet itself, `FaceCabRig.qml`; the shelf's words say what plays |

Bulwark and Apex fronts were drawn from memory: their slices check them against a public photo or the
maker's page (proportion and order only, nothing stored) and say which.

## 3. Contracts and integrations  (architect)
Done, on the branch. ADR 0417. No protocol or session change; AS Amp state 3, AS Cab state 4.

| Contract | File |
|---|---|
| Parts list, player, power stage, power valves | `common/dsp/include/sonora/dsp/{circuit,circuit_cell,power_stage,power_tubes}.h` |
| A head, the registry, the engine | `plugins/native/amp/src/heads/{head_spec,heads,head_engine}.h` |
| What is published about a head | `plugins/native/amp/tests/heads/head_facts.h` |
| Netlists from the same list | `plugins/native/measure/include/sonora/measure/spice_circuit.h` |
| Cabinets, speakers, microphones, places, partners | `common/cabinets/include/sonora/cabinets/catalog.h` |
| Cabinet model and parts | `plugins/native/cab/src/cab_model.h` |
| A head's cabinet choices resolved | `common/cabinets/include/sonora/cabinets/rig.h` |
| A cabinet as an amplifier's load; as a stage | `plugins/native/cab/src/{cab_load,cab_stage}.h` |
| A head with its load: the one door | `plugins/native/amp/src/heads/head_rig.h` |
| Panel variants, catalogue for QML | `ui/qt/src/{plugin_faceplate,cabinet_catalog_map}.h` |

A contract changes only through the architect. A stub refuses with its reason; none plays silence.
Acceptance: `table_only_grew` in `suite_heads.cpp`; `native_cabinets_catalog`, `native_cabinets_rig`.

## 4. DAW core  (rt-engineer)
N/A - no engine change. Choices reconfigure in `prepare()`, which is live already (5defef6c7).

## 5. Plugins, DSP, host  (dsp-engineer)
- **A1** `circuit_cell.cpp`. **A2** `power_stage.cpp`, `power_tubes.cpp` (figures from Koren's article or
  fitted to a maker's sheet, error stated). **A3** `head_engine.cpp`: oversampling, gate and Tight,
  loop, level, knobs at control rate, mono shortcut.
- **H1-H9**, one agent a head: `heads/<name>.cpp`, `tests/heads/<name>.cpp`, `FaceHead<Name>.qml`.
  An agent edits only its three files and its reference folder. Of `power.load` a head writes only
  `nominal_ohms`; it is run and exported through `loaded_head()`.
- **K1** cabinets: `cab_model.cpp`, `cab_response.cpp`, all of `speakers/`, `boxes/`, `mics/`. Reads the
  speakers' and microphones' published curves into the note first, with links and reading error.

The rig (ADR-0417 section 9):
- **A2b** the eddy branch of `SpeakerLoad` in the power stage: one more state, in `solve`, `commit`,
  `reset`, `copy_state` and the slopes. Test: a small signal's load current against |Z| of the formula
  in `cab_load.h`, 20 Hz to 10 kHz, 0.2 dB; with both values 0, bit-identical to before.
- **L1** `cab_load.cpp`, `speaker_coils.cpp`, and `cab_model.cpp` taking `box_stiffening()` from it
  instead of its own. Reads the makers' impedance curves into the note first. Test: each fit against its
  published points, error stated; the peak where the response's alignment has it; worst origin carried.
- **L2** `cab_stage.cpp`. The rate conversion moves out of `cab.cpp` to `cab_resample.{h,cpp}` in a commit
  of its own that changes nothing else. Test: equal to AS Cab with the same choices, 1e-6, at 44.1, 48
  and 96 kHz; the same setup twice keeps the response.
- **R1** AS Amp: `start_head()` through `cabinets::rig()` and `loaded_head()`, then `CabStage`;
  `render_voice()` runs it after `head_.process()`, before output and mix; `on_reset()`; `ui_hints()` and
  `response()` with the curve (`cab_setup()`, `miked_magnitude_db()`; `kNoCurveDb` for other voices and
  `cab` off). A cabinet that refuses refuses the head, with a notice. Tests in a new `suite_rig.cpp`.
  A3's engine needs no change: it calibrates with whatever load the spec carries.
Acceptance of the rig: old voices and the capture bit-identical; latency equal with `cab` on and off and
for every shape; AS Amp with `cab` on equals AS Amp with it off into AS Cab at the same choices (1e-5); a
change of speaker moves the output with `cab` off.

Acceptance of the heads: the tolerances of ADR-0417 section 6; restarts and loop misses 0 at gain 10.

## 6. UI  (ui-engineer)
- **U1** `FaceHeadShelf.qml` with the voice list, shared head parts (shell, jack, rocker, fronts:
  `FaceHeadParts*.qml`), `FaceplateHeads.qml`; the voice dial of the plain panel becomes a list, since
  fourteen names crowd a dial.
- **K2** `FaceplateCabs.qml`, `FaceCabFront.qml`, `FaceCabPlate.qml`, `FaceCabCurve.qml`. New microphones,
  places, speaker and distance are offered only with a new shape. Each drag has a button or list too.
- **U2** `FaceCabRig.qml` in `FaceplateHeads.qml`, between front and shelf (900 x 330). `FaceCabFront.qml`
  gains `ids` (which parameter is position and distance; AS Cab's by default), `mic` as a catalogue number
  given by its owner, and `miked` (false: no microphone, no side view), and is drawn at 0.59 of its size.
  `Push` and `Bar` leave `FaceplateCabs.qml` for `FaceCabPush.qml` and `FaceCabBar.qml`. The curve is
  `FaceCabCurve.qml` as it is. AS Cab's panel must not change. The shelf's cabinet words become the rig
  that plays, "matched" or chosen, or "cabinet off". The generic telemetry must not draw an empty
  "response" graph for the older voices.
Acceptance of U2: every `cab_*` parameter moved from the panel, position and distance by drag and by list;
"matched" names what `cabinets::rig()` gives for all nine heads; `test_faceplate_cabs` green unedited.
Acceptance: `test_faceplates`; a test drags the microphone and reads `position` and `distance`; for each
head, `keys` equals the controls its spec reads.

## 7. Tests  (tester)
**T** `spice_circuit.cpp`; the generic checks in `suite_heads.cpp` over every head, switch position and
channel (section 6 of the ADR, printed volts, stated ranges, count of assumed parts, `keys`); cabinet
checks (the far on-axis response against each speaker's points, place and distance monotonic, curve
equals the response's transform within 0.5 dB); committed references under
`plugins/native/amp/tests/spice/<name>/`; deny list gains evh, 6505, vintage30, g12t, g12m, sm57,
r121, md421, at4050, boogie, rivera, fryette, vht (not "rectifier" or "orange": ordinary words).
The power stage's netlist has the whole load, eddy branch included, and comes from `loaded_head()` with
the partner's cabinet. Loop misses are 0 for every head with every speaker.
ngspice runs in the generator, never in CI. Labels: `native`, `dsp`. Suites under 60 s with
`SONORA_DSP_QUICK=1`; a heavy one is split, not trimmed.

## 8. QA  (tester, owner)
Owner listens, level matched, on own takes, each head with its cabinet; recorded as opinion. Change
head, channel and cabinet while playing. Null a session saved before against a render from before.

## 9. Quality checks
RT audit of A1-A3 (no allocation, lock, log, throw; bounded iterations). CPU per head and quality with
`sonora-dsp-measure`, into `quality.json`. If any head misses class E at 4x, eco becomes the default;
if eco misses, back to the architect. Nothing is marked EXPERIMENTAL (owner). Reviewer: append-only
tables, old voices and cabinets bit-identical, origins against the note.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
The rig's slices (A2b, L1, L2, R1, U2) start from `feat/classic-rig`, which holds A1 to A3, K1, K2, U1 and T
as they landed and is merged into `feat/classic-heads` before H and P are integrated. Every other slice
starts from the head of `feat/classic-heads`. Nobody builds: one build at the end
(coordinator), then one fix round. ngspice is not a build: H and T slices run it.

| Slice | Agent | D | Risk | Tier | Sub-branch | Can start | Files |
|---|---|---|---|---|---|---|---|
| A1 cell solver | dsp-engineer | M | med | sonnet | heads/a1 | now | `common/dsp/src/circuit_cell.cpp`, `common/dsp/tests/test_circuit_cell.cpp` |
| A2 power stage, valves | dsp-engineer | M | med | sonnet | heads/a2 | now | `common/dsp/src/power_{stage,tubes}.cpp`, `common/dsp/tests/test_power_stage.cpp` |
| A3 engine | dsp-engineer | M | med | sonnet | heads/a3 | now, against the headers; sound needs A1, A2 | `amp/src/heads/head_engine.cpp` |
| H1 razor ... H9 apex | dsp-engineer, one each | M | med | sonnet | heads/<name> | now: spec, facts, face; sound needs A | three files each (section 5) |
| K1 cabinet model | dsp-engineer | M | med | sonnet | heads/cab | now | `plugins/native/cab/src` |
| K2 cabinet panel | ui-engineer | M | med | sonnet | heads/cab-ui | now; curve needs K1 | `ui/qt/qml/FaceplateCabs.qml`, `FaceCab*.qml`, its test |
| U1 head shelf, shared parts | ui-engineer | M | low | sonnet | heads/ui | now, first: H faces use its parts | `FaceplateHeads.qml`, `FaceHeadShelf.qml`, `FaceHeadParts*.qml`, `plugin_face_racks.cpp` |
| T references, suites, deny list | tester | M | med | sonnet | heads/test | now; references need H | `measure/src/spice_circuit.cpp`, `amp/tests/suite_heads.cpp`, `cab/tests` |
| A2b eddy branch | dsp-engineer | S | med | sonnet | rig/load-branch | now (A2 landed) | `common/dsp/src/power_stage.cpp`, `common/dsp/tests/test_power_stage.cpp` |
| L1 load of a cabinet | dsp-engineer | M | med | sonnet | rig/load | now | `cab/src/{cab_load,speaker_coils,cab_model}.cpp`, `cab/tests/test_cab_load.cpp`, `cab/CMakeLists.txt`, the note |
| L2 cabinet stage | dsp-engineer | M | med | sonnet | rig/stage | now | `cab/src/{cab_stage,cab_resample,cab}.cpp`, `cab/src/cab_resample.h`, `cab/tests/test_cab_stage.cpp`, `cab/CMakeLists.txt` |
| R1 the rig in AS Amp | dsp-engineer | M | med | sonnet | rig/amp | now, against the headers; sound needs L1, L2 and a head | `amp/src/{voice_render,amp,rig_response}.cpp`, `amp/src/amp_impl.h`, `amp/tests/suite_rig.{h,cpp}`, `amp/tests/suite.cpp`, `amp/CMakeLists.txt` |
| U2 the cabinet in the head's editor | ui-engineer | M | low | sonnet | rig/ui | now (U1, K2 landed); curve needs R1 | `FaceCabRig.qml`, `FaceCabPush.qml`, `FaceCabBar.qml`, `FaceCabFront.qml`, `FaceplateCabs.qml`, `FaceplateHeads.qml`, `FaceHeadShelf.qml`, `ui/qt/CMakeLists.txt`, `ui/qt/tests/test_faceplate_rig.cpp` |
| T2 the rig in the suites and netlists | tester | S | med | sonnet | rig/test | now (T landed) | `amp/tests/suite_heads.cpp` (specs through `loaded_head()` with `cabinets::rig()`; the eddy values in `signature`; loop misses over the six speakers), `measure/src/spice_circuit.cpp` (the eddy branch between `LCOIL` and the resonance) |
| P presets, help | dsp-engineer | S | low | haiku | heads/presets | when H lands | `docs/plugins/help/{amp,cab}.json`, presets |

A head's face starts with the parts that exist (`FacePanel`, `FaceKnob`, `FaceToggle`) and takes U1's
shell when it lands; it waits for nothing.

What is known of each head, for its slice (marks are the note's):

| Slice | Note | State |
|---|---|---|
| H1 razor | 1 | preamp and power confirmed; supply volts, transformer and part of the rhythm routing assumed |
| H2 brass | 2 | amplifier confirmed; cascade values, volts, transformer assumed |
| H3 crown head | 3 | confirmed; follower and power volts, grid leaks doubtful; pentode bias and transformer assumed |
| H4 anvil | 4 | confirmed, with volts to check against; one capacitor and one plate resistor doubtful |
| H5 chime | 5 | confirmed; no middle control; master and inductances assumed |
| H6 bulwark | 8 | every value assumed; make-up from the manual |
| H7 forge | 6 | confirmed for the two-channel relative; boost and notch sense doubtful; routing assumed |
| H8 ember | 9 | every value assumed |
| H9 apex | 7 | confirmed for the 50 W version (owner's decision on the notice is in the note); 100 W power section assumed |

Integrator: integrator agent, in the order `feat/classic-rig`, A2b, L1, L2, R1, U2, T2, H, P.
PR grouping: this is one feature and one PR; heads without cabinets, or either without the panel, would
be half of it. The other open amp and cab items join only if they touch the same files.
Single PR title: "AS Amp and AS Cab: nine classic heads solved as circuits, cabinets made of parts".

## 12. Risks and open questions
| Question | Decided default |
|---|---|
| CPU: the estimate is over class E at 4x | eco 2x as default if measured so; ADR-0417 Consequences names the next steps |
| Bulwark and Ember have no published values | ship, help says the values are ours |
| Speaker and microphone curves read by eye | sixteen points at most, a second reader on two |
| A cell needs more parts, nodes or triodes than the limits | ask the architect; do not drop a part |
| Two heads want the same new parameter | ask the architect; nobody appends to `amp.h` |
| A speaker's coil figures are not published | assumed and marked, from the nominal ohms and a like speaker's curve; never left at 0, which refuses the head |
| The rig is over class E in eco | back to the architect: first a shorter response, then one convolver for a mono input |
| AS Cab after a head with `cab` on | allowed; panel and help say it is two cabinets |
| Size of the 2x12 closed cabinet | assumed, marked |

## 13. Done =
- [x] contract on the branch
- [ ] every slice merged into the feature branch by the integrator
- [ ] the build compiles; tests of section 7 pass (commands and output in the PR)
- [ ] CPU measured for every head and quality
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
