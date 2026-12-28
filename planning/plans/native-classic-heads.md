# Plan: native.classic_heads - five classic amplifier heads and their cabinets in AS Amp and AS Cab

Status: draft
Written by: researcher (asked for by the coordinator, 2026-12-27)   Dispatched by: lead   Architect sign-off: pending
Every section is filled or says `N/A - <reason>`.
Research and every source: `brain/research/2026-12-27-classic-guitar-heads-and-cabinets.md`.
Builds on `native-amp-cab-voices.md` (ADR-0392) and absorbs its slices D (Chime, Razor, Anvil)
and E (second microphone: still later; distance: here).

## 1. Goal and user experience  (architect)
In AS Amp the user picks a head; the panel changes to that head's own faceplate and controls. In
AS Cab the user sees the cabinet drawn with its speakers, reads what they are (size, watts,
magnet, impedance), sees the frequency response of what is being heard, picks a microphone and
drags it over the speaker.

Gap today: four generic voices on one panel; no head's own channels, switches or feedback loop;
six generic cabinets with no drawing, speaker data or curve; no tie between a response and a
speaker's published figures.

The five heads (names are ours; the right-hand column never leaves `brain/` and `planning/`):

| Order | Voice | Basis (provenance only) | Covers | Own controls beyond ADR-0392 |
|---|---|---|---|---|
| 1 | Razor (new) | 120 W 6L6 high-gain head (5150 / 6505) | Gojira c. 2008-2011, Slipknot Iowa (disputed), Foo Fighters live 2011 | channel rhythm/lead, crunch, bright; pre and post gain; presence, resonance |
| 2 | Brass (new) | 1959 100 W with the cascade modification | Green Day, Dookie and American Idiot | two volumes, cascade switch, presence, bass, middle, treble |
| 3 | Crown (upgraded in place, new version behind a parameter) | 2203 master-volume 100 W | the classic; Foo Fighters (Marshall), Friedman-type relatives | preamp, master, presence, b/m/t |
| 4 | Anvil (new) | two-channel rectifier head | Gojira early | gain, b/m/t, presence, master; vintage/modern; silicon/tube rectifier; 6L6/EL34 |
| 5 | Chime (new) | 30 W EL84 top-boost | Foo Fighters (Shiflett) | volume, treble, bass, cut, master |

Order is by evidence and by how many of the four bands it serves. Not in this plan: VHT, Rivera,
Orange, Friedman, Fender Tonemaster, the EVH three-channel head (no circuit researched).

Cabinets (appended choices, one per head):

| New choice | Drawing | Speaker, our name | Data on screen | Basis | For |
|---|---|---|---|---|---|
| 4x12 Slant | angled closed 4x12 | Broad 75 | 12 in, 75 W, ceramic, 16 ohm | G12T-75 cabinet | Razor, Crown |
| 4x12 Warm | straight closed 4x12 | Warm 25 | 12 in, 25 W, ceramic, 16 ohm | 25 W vintage cabinet | Brass, Crown |
| 4x12 Big Box | oversize closed 4x12 | Forward 60 | 12 in, 60 W, ceramic, 16 ohm | rectifier cabinet | Anvil, Razor |
| 4x12 Tight | straight closed 4x12 | Tight 20 | 12 in, 20 W, 16 ohm (magnet unconfirmed: not shown) | EVH cabinet | Razor |
| 2x12 Bell | open-back 2x12 (**two** speakers) | Bell 15 | 12 in, 15 W, alnico, 16 ohm | top-boost combo | Chime |

A new 4x12 is drawn with four speakers; the 2x12 is drawn with two, because four would be false.

Out of scope: captures or impulse responses of real gear, a second microphone, room, stereo
speaker picking (four identical modelled speakers sound the same: clicking another is cosmetic
and is not offered), a cabinet inside AS Amp.
Acceptance: each voice and new cabinet is selectable; a session saved before renders the same,
sample for sample; no deny-list term appears in code, strings, assets or presets.

## 2. Design  (visual-designer)
One spec per head and per cabinet (skill `faceplate-design`), in `docs/design/amp-heads/<voice>.md`
and `docs/design/cabs/<name>.md`, before any drawing code. Original art drawn in `QPainter` or
own SVG, nothing traced from photos or product assets; no logo, badge, script lettering or model
number. Layout, control types and colour mood follow the real unit:

| Head | Panel mood and layout (visual-designer to confirm against public photos) |
|---|---|
| Razor | black tolex, black panel, a single long row of black knobs, two channel blocks left and right of a shared EQ, red jewel |
| Brass | black tolex, gold brushed panel, white piping, cream-capped knobs, four inputs at the left (drawn, decorative) |
| Crown | as Brass with the master-volume row order and its own trim so the two are told apart |
| Anvil | diamond-plate metal front, black knob strip in two channel rows, rectifier and bias switches drawn |
| Chime | dark panel with a red-brown band, diamond grille below, pointer knobs, cut and master at the right |

The values above are memory-level descriptions, **unverified**; the spec cites what it looked at.
A maker's trade dress (for example a distinctive grille pattern) is not copied exactly.

Cabinet drawing: front elevation with the grille optionally lifted to show the speakers (cone,
dust cap, surround, frame), size proportions from the research table, a plate with speaker name
and data, the microphone drawn at the chosen position and distance on one speaker.
Acceptance: the owner approves each head's and cabinet's spec (rendered once) before slice U.

## 3. Contracts and integrations  (architect + owner engineer)
One ADR (number reserved by the coordinator), travelling with slice A; no protocol change, no
session format change.
- AS Amp: `voice` choices appended (Razor, Brass, Anvil, Chime; Molten stays 4, so existing
  values do not move). New per-voice parameters appended (channel, crunch, cascade, resonance,
  mode, rectifier, tubes, cut, volume 2); `state_version` 3. Crown's upgrade is a parameter
  (`crown_rev`, default = old) so old mixes render the same.
- AS Cab: `cabinet` choices appended (7..11); `mic` appends condenser; `position` appends mid-cone
  and surround; new `distance` (0 default = today's sound, bit exact); `state_version` 4.
- UI: the face of a plugin may depend on a choice parameter's value (today `only_when` hides
  controls but cannot swap panel style). The descriptor table gains face variants; UI only.
- Response curve: AS Cab publishes the magnitude of the loaded or computed response through the
  analytic response API of `plugins.response-graphs` (computed off the audio thread).
Acceptance: parameter-table tests show old keys and values unchanged.

## 4. DAW core  (rt-engineer)
N/A - no engine change. Voice and cabinet changes reconfigure in `prepare()`, as today.

## 5. Plugins, DSP, host  (dsp-engineer)
- `plugins/native/amp/src/voice_spec.cpp` is split first: one file per head under `src/voices/`.
- What the five need that the engine lacks:
  1. a negative feedback loop around the power stage (solved or a measured-equivalent filter),
     with presence and resonance in it, switchable off (Anvil modern, Chime);
  2. cathode bias with its shift (Chime);
  3. cascade and channel switching (Brass, Razor);
  4. selectable rectifier sag and tube type (Anvil);
  5. tone stacks: values from the research table; a two-control top-boost network in
     `common/dsp` for Chime; per-voice cathode capacitors and coupling values in `StageSpec`.
- Slice R before any voice: read the published schematic of each head, record every value with
  its source and revision in the research note. A value not found is marked "our choice".
  Only published schematics and freely licensed analyses (ADR-0004); GPL-compatible code may be
  reused with attribution (`tonestacks.lib` is LGPL-2.1-or-later).
- Cabinets: each speaker is a parameter set (Fs, box, break-up, upper roll-off) anchored to the
  datasheet figures; the existing six cabinets are not touched.
- CPU: class as `quality.json` of amp and cab (class E with the cab); measure per voice; over it,
  an eco mode or the voice stays gated (ADR-0011 3.5).
Acceptance: `SONORA_DSP_QUICK=1` suites `native_amp`, `native_cab`, `dsp_tone_stack` pass, under
about 60 s each.

## 6. UI  (ui-engineer)
- Face variants per head (new header and one table per head; `plugin_face_racks.cpp` is not grown).
- Cabinet view: drawing, speaker plate, microphone dragged over one speaker (snaps to the
  positions; vertical drag or a knob for distance), microphone selector, response curve
  20 Hz - 20 kHz on a log axis, +12 / -36 dB, updated within one frame of a change. The curve
  includes microphone, position, distance and cuts, and also shows a loaded `.wav`.
- Every graphic control has a keyboard and value-list equivalent.
- Help: `docs/plugins/help/{amp,cab}.json`.
Acceptance: `test_faceplates` passes; a UI test drags the microphone and reads `position`.

## 7. Tests  (tester)
Without the hardware, "correct" means faithful to the published circuit and figures, not
"sounds like the record". State that in the help.
1. Tone stack: ToneStack against the analytic response (exists), per new value set, 0.5 dB.
2. Circuit oracle: ngspice netlists of the published schematics (our own transcription) as
   checked-in reference CSVs: small-signal response per stage and whole preamp within 2 dB
   50 Hz - 8 kHz; static transfer curve per stage; harmonics 2-5 at three gain settings within
   3 dB. ngspice runs in the generator script, not in CI.
3. Stated figures: Razor presence +10 dB at 2 kHz and resonance +10 dB at the low resonance
   (+/-1.5 dB); Chime bright rise more than 8 dB at 10 kHz at half volume.
4. Behaviour: distortion rises with gain; Anvil modern has no feedback; silicon sags less than
   tube; levels matched across voices; aliasing bound; no denormals; old golden files unchanged.
5. Cabinet: each response's -6/-10 dB edges and resonance against its speaker's figures;
   position and distance move the response monotonically; `distance` 0 is bit exact.
6. Names: a test runs the deny list over voice names, cabinet names, help, presets and asset
   names (add evh, vox, rectifier, 6505, orange, vintage30, g12, sm57, r121, md421; Vox already
   listed).
Deliverables: `plugins/native/{amp,cab}/tests/`, `tools/` netlist generator.

## 8. QA
Owner listening, level matched, same DI takes (the owner's own), each head with its cabinet:
the only judge of "close enough", and recorded as opinion. No fitting against commercial plugins
(ADR-0011) or against separated commercial recordings. Change head and cabinet while playing; load
a pre-change session and null it against a render from before.

## 9. Quality checks
RT audit of the feedback loop and any new per-sample path (no alloc, lock, log, throw); CPU per
voice with `sonora-dsp-measure` in `quality.json`; no file past ~500 lines; code review on the
append-only parameter rule.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`,
`design-faceplates.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| R schematic values, speaker gaps | researcher | M | med | sonnet | heads/research | main | `brain/research` |
| V faceplate and cabinet specs | visual-designer | M | low | sonnet | heads/design | main | `docs/design` |
| A feedback loop, split voice table, parameter appends, ADR | dsp-engineer | L | med | sonnet | heads/core | R | `plugins/native/amp`, `common/dsp` |
| B Razor, Brass, Crown rev | dsp-engineer | M | med | sonnet | heads/b | A | `amp/src/voices` |
| C Anvil, Chime | dsp-engineer | M | med | sonnet | heads/c | B | `amp/src/voices`, `common/dsp` |
| D five cabinets, condenser, positions, distance, curve data | dsp-engineer | M | med | sonnet | heads/cab | R | `plugins/native/cab` |
| U face variants, cabinet view, help | ui-engineer | L | med | sonnet | heads/ui | V, A, D | `ui/qt`, `docs/plugins/help` |
| T oracle netlists, name test, QA | tester | M | med | sonnet | heads/test | R | `tests`, `tools` |

PR grouping: first PR Razor + Brass + their cabinets, complete (DSP, faces, cabinet view, tests);
second PR Crown rev, Anvil, Chime and the other three cabinets. Contract part (A's parameter
table, face variants) lands first per `planning.md`.
Integrator: integrator agent. PR titles: "AS Amp: Razor and Brass heads with their cabinets",
"AS Amp: Crown, Anvil and Chime heads with their cabinets".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Voices inside AS Amp, or one plugin per head? | Voices with face variants: ids and sessions unchanged |
| Cabinets the bands used on records are unconfirmed (all four bands) | Ship the head's usual partner; claim nothing about records |
| Slipknot's main amps (VHT, Rivera) are not covered | Later plan if a published schematic is found; Razor stands in |
| Rectifier and 5150 stage values not yet read | Slice R; if not found, voice by stated behaviour and say so |
| "Close to the real unit" against trade dress | Layout and colour mood only; architect and owner check each spec |
| "Own descriptive names" against `AS <Name>` rule | Voice and speaker names are choices inside AS Amp / AS Cab, not plugins |
| `position` choices appended out of physical order | Fine: the drawn view orders them; the list shows names |
| No published cabinet response exists | Curve is our model's, labelled "model", never traced from a datasheet |

## 13. Done =
- [ ] contract part merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
