# Plan: surround.bus - Multichannel buses and surround panning (5.1, 7.1)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15
Grouped items: ships in ONE PR with surround.binaural (context: surround
mixing); this is the first half. Independent of the video group. Optional
post-launch work (ADR-0025). Verified 2026-11-15: nothing on origin/main
implements it (buses are stereo; `TrackMix.pan` is one float).

## 1. Goal and user experience  (architect)
The user creates a bus or master with a layout (mono, stereo, LCR, 5.1, 7.1).
A track routed to a surround bus shows a surround panner (square field with
speaker markers, divergence, LFE send); position automates like stereo pan.
Meters show one bar per channel in layout order (L R C LFE Ls Rs [Lrs Rrs]).
Bounce of a surround bus writes an interleaved multichannel file (ADR-0054).
Out of scope: object audio, fold-down monitoring, height channels.
Acceptance: a mono track panned to rear-left of a 5.1 bus lands in Ls only
(others below -90 dB); constant power at every position.

## 2. Design  (visual-designer)
Surround panner faceplate and multichannel meter, `docs/design/surround.md`,
own names, no brand. Reviewed before slice D.

## 3. Contracts and integrations  (architect + owner engineer)
ADR-0257 (layouts, channel order, panner law). New header
`common/model/include/sonora/model/channel_layout.h`: `enum class Layout`
{Mono, Stereo, Lcr, Surround51, Surround71}, `channel_count(Layout)`,
`kMaxBusChannels = 8`. The bus gains `layout` (default Stereo; old sessions
load as before). `TrackMix` gains `pan_xy`, `lfe_send_db`, `divergence`, used
when the destination is not stereo. Ops `SetBusLayout` and `SetSurroundPan` in
`op_surround.h`. Panner is a pure function in `engine/dsp` `surround_pan.h`:
`gains(Layout, x, y, divergence, float out[kMaxBusChannels])`, no allocation.
Buses are sized for kMaxBusChannels at session creation, so a layout change
never allocates on the audio thread. Fake: `FixedGainPanner`.
Reserved numbers: ADR 0257, protocol 86, session-file bump.
Acceptance: contract test: unit power over a grid of positions; old sessions load.

## 4. DAW core  (rt-engineer)
Mix graph carries up to 8 channels per bus, preallocated at session create. A
layout change is planned off thread and swapped by pointer on the audio thread
(existing plan swap). Output routing maps layout channels to hardware outputs.
No alloc, lock or throw in `Session::process()`. Paths: new
`engine/control/surround_plan.h/.cpp`, `engine/dsp/surround_pan.cpp`;
`mix_planner` is large, so split it first, as the first commit of slice C.
Acceptance: RTSan clean; allocation-hook test across a layout swap.

## 5. Plugins, DSP, host
Inserts on a surround bus: a plugin whose channel count matches runs; others
are bypassed with a visible mark, never silently. Host change only if the
mismatch path needs it (plugin-engineer); otherwise none.

## 6. UI  (ui-engineer)
Layout picker on bus creation and strip, surround panner, N-channel meter,
two-axis automation lane, bound to `SetBusLayout` and `SetSurroundPan`.
Regenerate and open mixer and panner scenes in docs/images.

## 7. Tests  (tester)
`engine/dsp/tests/test_surround_pan.cpp` (power, rear-left isolation, LFE),
`engine/control/tests/test_surround_plan.cpp` (swap, no allocation), op codec
and undo, session back-compat, 5.1 bounce channel count. Labels engine, model.

## 8. QA  (tester)
Create a 5.1 bus, route two tracks, sweep the panner, watch six meters, bounce
and check six channels in order, undo the layout change.

## 9. Quality checks
RTSan and TSan on the plan swap; rt-safety-auditor on the mix path; CPU of an
8-channel bus within the per-track budget (measure). Files under 500 lines.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`. Refactor (the mix_planner split) is its own commit.

## 11. Dependencies and order
Contract A -> B, C, D, E in parallel -> integrator -> one PR with surround.binaural.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract: layout, ops, panner signature, fake, ADR | rt-engineer | M | high | opus | plan-sb-a | main | common/model, engine/dsp |
| B design spec | visual-designer | S | low | haiku | plan-sb-b | main | docs/design |
| C mix graph, panner DSP, plan swap | rt-engineer | L | high | opus | plan-sb-c | A | engine |
| D panner and meters UI | ui-engineer | L | med | sonnet | plan-sb-d | A, B | ui |
| E tests and allocation-hook test | tester | M | low | sonnet | plan-sb-e | A | engine tests |
Integrator: rt-engineer named by the lead.
Single PR title: surround: 5.1/7.1 buses and panning, binaural panning

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Panner law | pairwise constant power (VBAP-style), specified in ADR-0257 |
| Layouts beyond 7.1 | no; kMaxBusChannels = 8 |
| Hardware outputs fewer than the layout | refuse the route at setup with a message |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
