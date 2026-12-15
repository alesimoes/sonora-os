# Plan: guitar-spectral-rebuild - Rebuild a distorted guitar toward a reference

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-15
Reserved: ADR-0379 (tentative; the coordinator confirms the number at launch,
`tools/pre-pr.sh` checks it against main and open PRs). Protocol: the next
minor version, reserved by the coordinator at launch.

## Amendment 2026-12-15: offline spectral match, fine detail, closed loop (owner; ADR-0379 §5-§6)
Overrides the sections below where they disagree.
- Core: OFFLINE spectral match (ADR-0379 §6), not a plugin. The analyser
  bounces the guitar bus (ADR-0305 offline bounce), fits a per-bin gain curve
  G (FFT 131072 at 48 kHz, 0.37 Hz/line, -24..+12 dB, faded outside 80 Hz-10 kHz)
  in a closed loop (measure -> update G and layers -> render through the real
  plugins -> measure; until `rebuild_within_tolerance` or 50 passes; iterations
  and stop reason reported), applies it as one FIR (minimum phase default,
  linear optional), and writes `Audio Files/<name>_NN.wav` + `.spectral.f32`
  (G) + `.spectral.json` (sidecar, re-open and refine from a fresh bounce).
- Apply (one mix.plan.apply, one undo): new audio track "Gtr Match" with the
  render, the guitar bus muted (original kept), body/presence aux layers fed
  from the new track. Refused while a take records.
- Resolution/tolerance (§5): display and tolerance curves 80 Hz-10 kHz at
  96-288 points/octave; user tolerance T (0.25-6 dB, default 1.5, `tolerance_db`, set in the window):
  fine 150 Hz-5 kHz within +/-T; 5-9 kHz at most T over
  target; mud/harsh <= ref + 1 dB; loudness +/-0.5 LU; low mono >= 0.8. Source:
  guitar bus only. The six regions are summary meters. Bells: preview only.
- Window: a plain spectrum view (reference, yours, remaining difference),
  a tolerance control (0.25-6 dB, default 1.5) that re-runs the loop,
  summary meters, iterations, stop reason, verdict (a warning when outside
  tolerance), Apply always enabled. No elaborate graph.
- Contract follow-up S1b (branch plan/guitar-rebuild-fine-detail): schema
  `sonora.guitar_rebuild/2`; `guitar_rebuild_curve.h`; `RebuildRender`;
  `match_gain`; caps; `rebuild_within_tolerance`; test `api_guitar_rebuild_fine`.
- Slices: S2 KEEPS analysis/reference/metrics/layer solver, ADDS the bounce,
  the loop and the render writer, and the core moves to a new neutral module
  `common/spectral_match` (S2a, below). S3 CHANGES: its aux-layer translation
  and the refusal while recording are reused as is; it adds AddTrack +
  AddSource + AddRegion + bus mute to the same MixPlanApply. S5 CHANGES to
  the plain spectrum view and the render progress; S4 shrinks accordingly.
  S7 (real-time per-bin plugin on the same core) is a later item, not planned.

## 1. Goal and user experience  (architect)
Owner request 2026-12-15: metal guitars are recorded already distorted (no
clean DI), so Tone Match (ADR-0309, needs a DI) does not apply. The user wants
the guitar *rebuilt* toward a reference (their own track or a full commercial
mix): "weight without muddiness, bite without harshness".

Decision (recorded in ADR-0379): **no new DSP plugin**. An analysis pass,
`sonora-analyze guitar-rebuild`, measures the guitar bus and the reference and
**proposes a chain of ordinary inserts and parallel aux buses** with visible
values, applied as **one undo step** (same model as Tone Match Apply). The
session's manual experiment is the template the pass fills in:
- Corrective EQ on the guitar bus (AS EQ, <= 6 bands) toward the target curve.
- Body layer: send -> aux with AS EQ band-pass (~110-950 Hz) -> AS Saturator.
- Presence layer: send -> aux with AS EQ band-pass (~1.6-5.2 kHz) + notch
  (default -3 dB near 3.3 kHz, centre and depth from the harshness probe) ->
  AS Saturator.
- AS Imager on the presence aux only (width); body and lows stay mono-safe.
Each layer's send level is solved so the summed result meets the target curve.

Flow: the user selects the guitar bus (or tracks) and a reference file + a
5-30 s region where guitars are exposed -> Guitar Rebuild window (reuses the
Tone Match window frame) -> Analyse -> per-band meters (current / target /
predicted) and the proposed chain -> Apply (one undo step) -> tweak any
ordinary insert by hand. Re-Analyse after Apply measures the result.
Out of scope: re-amping, neural fit, ML isolation as default, drums/bass,
automatic per-section variation, a fused single plugin.
Acceptance: on the fixture pair (§7) the applied chain meets the §5 criteria;
Undo restores the session byte-identical (session diff test).

## 2. Design  (visual-designer)
Reuse the Tone Match window layout (docs/design/tone-match.md): source/reference
pickers, region, ISOLATE (none|hpss|ml, default hpss), a 5-region band meter
row (low 80-150, body 150-500, low-mid 500-1.2k, presence 1.2-3.5k, bite
3.5-5k; plus "fizz" 5-9k as a warning meter), MUD and HARSH meters with
green/red against tolerance, proposed-chain list, Apply, "what cannot be
reached" notes. Own names only ("Guitar Rebuild"), no brand/artist/song.
Deliverables: `docs/design/guitar-rebuild.md`.
Acceptance: spec names every control, range and state; reviewed by ui-engineer.

## 3. Contracts and integrations  (architect + owner engineer)
Own small PR, merged first.
- `contracts/api/include/sonora/api/guitar_rebuild.h`: `RebuildTarget`
  (band dB per region, M/S per region, mud/harsh indices, crest), `RebuildProposal`
  (corrective EQ bands, list of layers: band edges, notch, drive, send dB,
  width, plus predicted metrics and unreachable notes). Plain data, JSON
  round-trip.
- Mix-assist wire: one command `mixassist.guitar_rebuild.apply` taking a
  `RebuildProposal` and the target bus; the engine creates the auxes, sends and
  inserts as one compound undo step. First check whether the existing
  mix_assist apply path (`contracts/api/include/sonora/api/mix_assist.h`) can
  already create aux buses + sends; if yes, reuse it and add only the
  proposal type (default: reuse; amend only if it cannot create buses).
- Fake in `contracts/api/testing/src/fake_engine_mix_assist.cpp`, wire test
  `contracts/api/tests/test_guitar_rebuild_wire.cpp`.
- ADR-0379 travels with this PR: decision, alternatives rejected, tolerances.
Acceptance: `ctest -L api` passes the new wire test; fake applies and undoes.

## 4. DAW core  (rt-engineer)
Engine handler for the apply command: build auxes/sends/inserts through the
existing session-edit operations on the control thread, one undo group. Nothing
on the audio thread; graph changes go through the existing non-RT topology
swap. Recording guard: refuse while a take records ("stop the take first"),
like Tone Match Apply.
Deliverables: `engine/control/src/mix_assist_guitar_rebuild.cpp` (new file),
`engine/control/tests/test_guitar_rebuild_apply.cpp`.
Acceptance: apply -> undo -> session equal; refused while recording; RTSan clean.

## 5. Plugins, DSP, host  (dsp-engineer)
No new processor. Analysis library in `plugins/analyze` (new files, each <500 lines):
- Reference spectrum: full mix -> `HpssSeparator` (common/stems, ADR-0165)
  harmonic part, then M/S: sustained distorted guitars in metal are mostly
  side-panned doubles, so the target is weighted toward S in 150 Hz-5 kHz;
  bass/kick leak below 150 Hz is excluded (target there = keep the user's own
  level, no correction). Honest: HPSS of a dense mix is an approximation; the
  window states it; `--isolate ml` uses the existing separator when present.
- Long-term average spectrum, 1/6-octave smoothed, loudness-normalised
  (LUFS-equal), compared per region; target = reference curve, clamped to
  +/-6 dB per region.
- Mud index: energy 200-500 Hz relative to 1-4 kHz; harsh index: peak-to-
  smoothed ratio of narrow resonances 2-5 kHz plus 5-9 kHz fizz ratio.
- Solver: corrective EQ first, then layer send levels by least squares on the
  region deltas, drive from crest-factor delta, notch at the largest 2.5-4.5 kHz
  resonance (default 3.3 kHz, -3 dB, Q 2). Predicts the result by rendering
  the proposed chain offline through the real plugins (sonora-analyze already
  renders chains: cmd_render_batch / cmd_tonematch).
Criteria (tolerances in ADR-0379): (superseded by the amendment above: user tolerance T); mud index <= reference + 1 dB; harsh index
<= reference + 1 dB and no new resonance > 4 dB above the smoothed curve in
2-5 kHz; integrated loudness of the bus within +/-0.5 LU of before (layers are
level-matched, so Apply does not just make it louder); mono fold-down below
300 Hz correlation >= 0.8.
CPU: chain of existing class-A/B inserts; total stays within each plugin's
declared class, no new class.
Deliverables: `plugins/analyze/app/cmd_guitar_rebuild.cpp` (+ stub),
`plugins/analyze/src/guitar_rebuild/{reference,metrics,solver}.cpp`.
Acceptance: fixture tests of §7 pass with `SONORA_DSP_QUICK=1` under 60 s.

## 6. UI  (ui-engineer)
Guitar Rebuild window per §2, bound to the §3 proposal type and apply command;
runs the analysis via the existing analyze runner used by Tone Match.
Deliverables: new window files beside the Tone Match window; menu entry.
Acceptance: UI tests against the fake engine: analyse -> proposal shown ->
Apply sends one command -> Undo; refused-while-recording notice shown.

## 7. Tests  (tester)
- `dsp_guitar_rebuild_metrics`: synthetic signals (pink noise shaped, injected
  3.3 kHz resonance, injected 300 Hz bump) -> indices detect them.
- `dsp_guitar_rebuild_solver`: synthetic "dull" source vs synthetic
  reference -> proposal meets §5 criteria after offline render.
- `dsp_guitar_rebuild_reference`: synthetic mix (guitar-like harmonic S +
  percussive centre) -> HPSS+side target within 2 dB of the clean stem.
- Wire, engine apply/undo, UI tests as in §3/§4/§6. No wall-clock: all offline,
  sample-count driven. Labels: api, control, dsp; targets reachable from
  `sonora_portable` (named `dsp_*`).
- Fixtures are generated in-test; no commercial audio in the repo.

## 8. QA  (tester)
Owner's metal session (local only, not committed) against a reference master
the owner chooses: analyse, apply, A/B, undo; listen for mud/harsh; confirm
meters agree with ears. Listening note in `docs/exit-tests/guitar-rebuild-listening.md`
(no song/artist names).

## 9. Quality checks
RTSan on the engine apply path; rt-safety-auditor on §4 only; files <500 lines;
code-reviewer focus: solver clamps, loudness match, undo grouping. Docs:
`docs/user/guitar-rebuild.md` (+ `.pt.md`), link from `docs/user/README.md` and
from `docs/user/tone-match.md` ("no DI? use Guitar Rebuild").

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`,
`design-faceplates.md` (no brand, artist, song in code/assets/docs; ADR-0011).

## 11. Dependencies and order
contract PR (S1) -> S2..S5 in parallel -> integrator -> one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract + ADR-0379 + fake | architect/plugin-engineer | M | high | opus | feat/guitar-rebuild-contract | main | contracts/api/..., brain/decisions/ADR-0379-* |
| S2 analysis + solver | dsp-engineer | L | med | sonnet | feat/guitar-rebuild/dsp | S1 | plugins/analyze/... |
| S3 engine apply (compound undo) | rt-engineer | M | high | opus | feat/guitar-rebuild/engine | S1 | engine/control/... |
| S4 design spec | visual-designer | S | low | haiku | feat/guitar-rebuild/design | main | docs/design/guitar-rebuild.md |
| S5 UI window | ui-engineer | M | med | sonnet | feat/guitar-rebuild/ui | S1+S4 | ui window files |
| S1b contract follow-up: fine curves, render ref, caps, tolerance | architect | M | high | opus | plan/guitar-rebuild-fine-detail | main | contracts/api/..., ADR-0379 §5-6 |
| S2a spectral match core (per-bin FIR, min/linear phase, sidecar codec) | dsp-engineer | M | high | opus | feat/guitar-rebuild/core | S1b | common/spectral_match/ |
| S6 tests + user docs | tester | M | low | sonnet | feat/guitar-rebuild/tests | S2,S3 | tests, docs/user/... |
Integrator: integrator (sonnet). Single PR title: "Guitar Rebuild: analyse a distorted guitar against a reference and apply layered parallel chain".
| S7 real-time per-bin plugin on the S2a core | dsp-engineer | L | high | opus | later item | after the feature | plugins/native/spectralmatch (rt-safety-auditor review) |
Grouping: S1 alone (contract PR); S1b alone (contract follow-up); S2-S6 ship together as one feature PR; S7 is its own later item and PR.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Native fused plugin vs proposed chain of inserts/auxes? | Proposed chain (visible, editable, reuses tested DSP, no new CPU class). Fused plugin rejected in ADR-0379. |
| Reference isolation from a full mix | HPSS harmonic + side weighting; ML when installed; window labels it approximate. |
| Does mix_assist already create aux buses+sends in one undo? | Unverified; S1 checks first, reuses if yes. |
| Use the multiband plugin instead of EQ band-pass + saturator per aux? | No: aux layers match the owner's working experiment; multiband stays available manually. |
| Width source | AS Imager on presence aux only, width <= 130 %, lows mono. |
| Is HPSS-of-mix target within 2 dB of a true guitar stem on real metal mixes? | Assumption; researcher measures on 3 freely licensed multitracks with stems. |
| Can bells reach +/-1.5 dB at 1/96 octave? | No (Q 18 max, ~1/12.5 oct); bells are a preview, the offline per-bin match is the core. |
| Apply when the loop stops outside tolerance? | Enabled (owner 2026-12-15): verdict, stop reason and residual shown with a clear warning; never blocks Apply. |
| FIR phase | Minimum phase default (no pre-ringing), linear optional, offline so no latency. |
| Does mix.plan.apply accept AddTrack/AddSource? | Decided: ADR-0307 amendment 2026-12-15, AddSource paired with a PlaceRegion in the same Compound, path under Audio Files/ checked at prepare; S3 implements it with the apply/undo/redo test. |
| Per-bin gain ringing at 0.37 Hz | G smoothed where the reference is unstable over time; researcher measures pre/post-echo. |
| Region default when no region chosen | Loudest 15 s with lowest percussive ratio. |

Needs owner decision: none (Apply outside tolerance: decided, stays enabled
with a warning). Owner confirms by ear in §8 and may
veto the "no fused plugin" default.

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
