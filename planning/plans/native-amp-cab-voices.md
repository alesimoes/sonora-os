# Plan: native.amp_cab_voices - AS Amp and AS Cab: real voices, tone stack, cabinet and microphone choice

Status: draft
Written by: dsp-engineer (first slice asked for directly by the coordinator, 2026-12-27)   Architect sign-off: pending
Sources: `brain/research/2026-12-27-reference-gear-per-plugin.md` section 3,
`planning/reviews/2026-12-27-usability-amp-colour.md` (AS Amp, AS Cab).

## 1. Goal and user experience
Pick an amplifier, set Gain and its tone controls; pick a cabinet, a microphone
and where it stands. Captures and impulse responses still load as before, and a
session saved before this sounds the same, sample for sample.
Out of this slice: the Chime, Razor and Anvil voices, a second microphone,
distance and room, a cabinet inside AS Amp, recorded responses or captures.

## 2. Design
The rack faceplates (`ui/qt/src/plugin_face_racks.cpp`). A control that does
nothing for the chosen voice or cabinet is not drawn. Own names only.

## 3. Contracts and integrations
ADR-0392. No contract or protocol change. Parameters are appended; `state_version`
goes to 2 (AS Amp) and 3 (AS Cab).

## 4. DAW core
N/A - nothing changes in the engine.

## 5. Plugins, DSP, host
`common/dsp/tone_stack`; `plugins/native/amp/src/voice_*`, `valve_curves`;
`plugins/native/cab/src/cab_voices`, `cab_cuts`.
Acceptance: `dsp_tone_stack`, `native_amp`, `native_cab`, `native_cab_file` pass.

## 6. UI
The two faceplate tables; help in `docs/plugins/help/{amp,cab}.json`.
Acceptance: `test_faceplates` passes.

## 7. Tests
`common/dsp/tests/test_tone_stack.cpp`, `plugins/native/amp/tests/suite_voices.cpp`,
`plugins/native/cab/tests/suite_voices.cpp`.

## 8. QA
Listen to each voice through each cabinet on a DI; change voice while playing.

## 9. Quality checks
RT audit of `VoiceEngine::process` and `CabCuts::process`. CPU per voice with
`sonora-dsp-measure`: unknown until it runs; over class E a voice needs an eco
mode before it ships (ADR-0011 section 3.5).

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Files |
|---|---|---|---|---|---|
| A tone stack, four amplifier voices, gate, tight | dsp-engineer | L | med | sonnet | `common/dsp`, `plugins/native/amp` |
| B six cabinets, three microphones, three positions, cuts | dsp-engineer | M | med | sonnet | `plugins/native/cab` |
| C faceplates and help | dsp-engineer | S | low | sonnet | `ui/qt`, `docs/plugins/help` |
| D Chime, Razor, Anvil; a cabinet inside AS Amp | dsp-engineer | L | med | sonnet | `plugins/native/amp` |
| E second microphone, distance, room | dsp-engineer | M | med | sonnet | `plugins/native/cab` |

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| New inserts open on Capture, because a port default is also what an old session holds | Later: the insert-creation path writes `voice` explicitly |
| CPU of four stages at 4x, stereo | Measure first; eco = 2x if over |
| Factory presets | None yet: the insert panel's preset row is not wired, and the family presets validate against the Tone Match search ranges |

## 13. Done =
- [ ] slices A to C built and their tests passing
- [ ] CPU per voice measured and in `quality.json`
