# Plan: surround.binaural - Binaural panning

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15
Grouped items: ships in ONE PR with surround.bus, as the second slice group of
its branch; starts after surround.bus slice A. Optional post-launch work
(ADR-0025). Verified 2026-11-15: nothing on origin/main implements it.

## 1. Goal and user experience  (architect)
A stereo bus gets a "Binaural" output mode: sources panned in the surround
panner are rendered to two channels for headphones through an HRTF. Out of
scope: head tracking, personalised HRTF.
Acceptance: a source panned hard left shows the data set's interaural time and
level difference (test uses the set's own measurements).

## 2. Design  (visual-designer)
N/A beyond the surround.bus faceplate; one "Binaural" toggle is added there.

## 3. Contracts and integrations  (architect + owner engineer)
ADR-0258 (HRTF source and licence). The bus gets `output_mode` {Direct,
Binaural}; op `SetBusOutputMode` in `op_surround.h` (created by surround.bus
slice A). HRTF data is content under `plugins/content`: our own free-licensed
or hosted third-party data (for example a CC-licensed SOFA set), never Apple's
or Avid's (ADR-0004); the licence is recorded in the ADR. Fake: HRTF with one
impulse per direction.
Reserved numbers: ADR 0258, protocol 87, session-file bump with the field.
Acceptance: contract test with the fake HRTF.

## 4. DAW core  (rt-engineer)
Renderer in the bus: fixed-size partitioned convolution with preallocated
state; the filter set is swapped by pointer on a plan change, never loaded on
the audio thread. Mode switch crossfades. No alloc, lock or throw.
Acceptance: RTSan clean.

## 5. Plugins, DSP, host  (dsp-engineer)
`engine/dsp/binaural.h/.cpp` and an offline SOFA-to-table converter under
`tools/`, output committed with its licence file. CPU class per ADR-0011 §3.5:
measure; ship with an eco mode (shorter filters) if over class.
UNVERIFIED (assumption): a free-licensed HRTF set exists whose licence the
image may ship. Hand to the researcher: list candidates and licences before
slice B.

## 6. UI  (ui-engineer)
"Binaural" toggle on the bus strip and panner. Regenerate and open the strip
screenshots.

## 7. Tests  (tester)
`engine/dsp/tests/test_binaural.cpp` (ITD/ILD, no allocation, reported
latency), op codec and undo, session back-compat. `SONORA_DSP_QUICK=1`, under
60 s; target reachable from `sonora_portable` and named `dsp_*`.

## 8. QA  (tester)
Pan a track around the head on headphones: the image moves smoothly; toggle
Direct and Binaural without a click.

## 9. Quality checks
RTSan; CPU measurement; rt-safety-auditor on the renderer; licence note in
brain.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`.

## 11. Dependencies and order
After surround.bus slice A. Same feature branch and PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract: output_mode, op, fake HRTF, ADR | rt-engineer | S | high | opus | plan-sn-a | surround.bus A | common/model |
| B HRTF data, converter, licence | dsp-engineer | M | low | sonnet | plan-sn-b | main | plugins/content, tools |
| C renderer in the bus | rt-engineer | M | high | opus | plan-sn-c | A, B | engine/dsp |
| D toggle UI | ui-engineer | S | med | sonnet | plan-sn-d | A | ui |
| E tests | tester | S | low | haiku | plan-sn-e | A | engine/dsp/tests |
Integrator: same as surround.bus.
Single PR title: surround: 5.1/7.1 buses and panning, binaural panning

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| HRTF licence | only CC0 or CC-BY data; otherwise ship none and gate the mode off |
| Crossfade on mode switch | 10 ms |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
