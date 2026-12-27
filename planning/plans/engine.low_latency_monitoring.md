# Plan: engine.low_latency_monitoring - Hear yourself without the mix's delay

Status: draft   (approved only by architect sign-off, below)
Written by: ui-engineer, from finding 3 of
`planning/reviews/2026-12-27-usability-mixer-recording.md`
Dispatched by: lead   Architect sign-off: pending
Built on 2026-12-27 on `feat/mixer-console-gaps`, at the coordinator's request
and ahead of the sign-off; not compiled or run yet. ADR-0394 is the decision and
differs from this draft in four things: the switch is not saved, the sends of a
monitored track keep playing (late), there is no "LOW LAT" on the strip (the
toolbar says it), and the crossfade is one block long. Sections 7 to 9 are open.

## 1. Goal and user experience  (architect)
Today a live input goes through its track's inserts and is then delayed to the
slowest path of the mix (`compensate()`, `engine/core/src/plan_graph.cpp`,
treats an armed track as any other). The review measured 1376 samples
(28.7 ms) on a session with nested buses and AS Finisher on the Master.

- A **Low Latency Monitoring** switch (Options menu, a lamp by the transport).
  Off by default, saved in the session.
- On: every track whose input is being monitored is heard straight from its
  input: trim, phase, HPF and LPF, fader, pan and mute stay; its inserts, the
  buses, the Master's inserts and the compensation are left out of what the
  performer hears. The strip shows its inserts greyed with "LOW LAT", so an
  amp that is silent to the performer is never a mystery.
- Playback of every other track, and of this one when it is not monitoring its
  input, does not change by a sample.

Out of scope: running our own plug-ins inside the engine process (an insert
costs one block by ADR-0012), hardware direct monitoring in the interface.

Acceptance: an impulse at a monitored input reaches the output in the same
callback, whatever the inserts and buses; with the switch off, a null test
against main is exact.

## 2. Design  (visual-designer)
The lamp's place and the strip's "LOW LAT" state, in Mix and Edit.
Deliverables / paths: a section in `brain/specs/ui-design.md`.
Acceptance: legible on a narrow strip and at 1280x720.

## 3. Contracts and integrations  (architect + rt-engineer)
What ADR-0394 decides:

1. **A direct path beside the graph, not a second compensation.** The plan
   carries a list of direct monitors (input, gain, pan, output channels). The
   audio thread adds them to the monitor outputs after the Master has been
   copied there. The track's graph node is given silence for the input's share
   while it is on, or the performer hears both.
2. **Every insert is skipped**, not only those that report latency: with
   out-of-process hosts each chain costs a block (ADR-0012 §1.5).
3. **A take is still placed by input latency plus compensation**
   (`Session::begin_take`): the performer plays to the mix, which still comes
   out that late. Only the way he hears himself changes.
4. **Bounces never contain the direct path.** Mixed after the bounce's tap;
   an offline bounce has no live input.
5. **Sends of a monitored track are silent while it is on**, with the graph's
   share. A reverb for the performer is a later item, wanted early by singers.
6. **Solo and mute** apply to the direct path as they do to the track.

Deliverables / paths: a command and a state-block flag in `contracts/api`, the
session field, the fake engine's behaviour and its contract test.
Reserved numbers: ADR-0394; protocol and session format from the coordinator.
Acceptance: `ctest -L contracts` green; CONTRACTS.lock updated.

## 4. DAW core  (rt-engineer)
Fixed-size direct list in the plan, sized with it; no allocation, lock or
throw. Input to direct and back crossfades over `monitor_ramp_frames`; a punch
crossfades from the graph (playback) to the direct path (input) on the same
curve as today.
Paths: `engine/core/src/session.cpp` (`render_monitor`), `graph_session.cpp`,
`plan_graph.cpp`; new files for the direct path.
Starts after `fix/record-stereo` lands: it changes the same files, and stereo
inputs need two channels here too.
Acceptance: the tests of section 7; RTSan clean.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processor or host change.

## 6. UI  (ui-engineer)
Menu item, lamp, the strip state; the switch reflects the engine's flag, never
the click.
Paths: `ui/qt/src/`, `ui/qt/qml/ChannelStrip.qml`, `keymaps/*.json`.
Acceptance: over the fake engine, the lamp stays off when the engine refuses.

## 7. Tests  (tester)
- Impulse at the input with an insert, nested buses and a latent Master: at the
  output in the same callback with the switch on, at the compensation without.
- The null test of the other tracks with the switch on.
- Punch in and out: no step above the ramp's.
- A take recorded with the switch on lands on the same sample as with it off.
- A real-time bounce with a monitored input holds none of the direct path.

## 8. QA  (tester)
A singer's headphones on real hardware: switch during playback, during a take,
arm and disarm, change the input.

## 9. Quality checks
RT audit (rt-safety-auditor), RTSan, TSan on the plan swap, CPU at 32 monitored
inputs, `docs/user/` page.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; the RT rules of `CLAUDE.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| Contract, fake, ADR-0394 | rt-engineer | M | high | opus | llm-contract | main after fix/record-stereo | contracts/api, common/model |
| Direct path | rt-engineer | L | high | opus | llm-engine | llm-contract | engine/core |
| Switch and strip state | ui-engineer | M | med | sonnet | llm-ui | llm-contract | ui/qt, keymaps |

Integrator: rt-engineer.
Single PR title: Low latency monitoring: hear the input without the mix's delay

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does a guitarist who plays through an amp insert accept hearing the dry DI? | Yes as a global switch, off by default; add a per-track exception if asked |
| Direct path before or after the Master fader? | After, scaled by it, so one fader still sets the headphones |
| Limiter on the Master is skipped: can the sum clip? | The output's own clip light shows it; no hidden limiter |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
