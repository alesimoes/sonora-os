# Plan: ui.render_performance - Measure and cut the UI's render cost

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-09
ADR: ADR-0365 reserved for the render budget and policy decided from the
measurements; it is written and lands with the first fix PR (the ADR travels
with the code it decides), not in this plan PR.

## 1. Goal and user experience  (architect)
Owner report: "the screen is slow as a whole; Sonora feels heavy to render".
Goal: measure first, then cut the largest costs, with numbers before/after.
Phase 1 (investigation) produces a reproducible profile and a ranked cost list
in `brain/research/ui-render-cost-2026-12.md`. Phase 2 lands the fixes, grouped
into at most three PRs by context (timeline, meters/mixer, plugin editors).
Out of scope: changing the scene-graph backend policy of ADR-0006; engine work.
Acceptance (measured on the reference machine, GPU driver not llvmpipe, 40-track
synthetic session, window 1920x1080, `--measure 20`):
- idle (stopped, nothing moving): process CPU < 3 % of one core, and no frame
  rendered when nothing changes (frame count over 20 s ≤ 5);
- playing, Edit window, meters on: frame p50 < 8 ms, p99 < 16.7 ms, process
  CPU < 35 % of one core;
- playing, Mix window (40 strips): same frame bounds, CPU < 40 %;
- point drag / scroll / zoom: p99 < 16.7 ms.
Baseline numbers go in the research note; targets may be re-set by ADR-0365
from the baseline, never loosened silently.

## 2. Design  (visual-designer)
N/A - no visual change intended; any fix that would change a look (e.g. meter
decay smoothing) is flagged in the research note for the designer.

## 3. Contracts and integrations  (architect + ui-engineer)
No cross-module contract. Tooling seams only:
- `sonora-ui --synthetic-session N` (or a generator writing a session folder
  under `tools/fixtures/`): N tracks with regions, waveforms, 3 automation
  lanes each, sends and inserts; deterministic.
- `ui/qt/src/measure.cpp` extended: frames rendered, GUI-thread tick, render
  thread sync/render time per frame (from `QQuickWindow` signals), content
  rebuild counts per `SceneItem`, polish counts, process CPU; CSV out.
- `tools/ui-profile.sh SCENARIO`: runs a scenario (idle, play-edit, play-mix,
  drag, scroll) in the UI container with `QSG_RENDER_TIMING=1`,
  `QSG_RENDERER_DEBUG=render`, optional `perf record -g`, and writes results
  under the scratch dir.
Reserved numbers: ADR-0365 (fix PR). Protocol/format: none.
Acceptance: `tools/ui-profile.sh idle` prints the CSV summary; the synthetic
session opens identically twice (hash of its model).

## 4. DAW core  (rt-engineer)
N/A - UI only. The research note records the engine's xrun/callback counters
beside each run, to show the UI does not disturb the audio path.

## 5. Plugins, DSP, host
Plugin editors are in scope only as render cost (Canvas views:
`CurveView.qml`, `SpectrumAnalyzer.qml`, `FrequencyResponseView.qml`,
`GainReductionHistory.qml`, loudness views...). No DSP change.

## 6. UI  (ui-engineer)
Phase 1 investigation checklist (researcher + ui-engineer), each item with a
number in the note:
1. Frames when idle: what keeps rendering (timers, animations, `running`
   bindings, meters at 60 Hz with silence). `QSG_RENDER_TIMING`, frame count.
2. `QSG_VISUALIZE=overdraw|batches|changes|clip`: overdraw and batch breaks
   per window; what changes every frame.
3. `perf record -g` on GUI and render threads: top symbols (scene rebuilds in
   `timeline_scene.cpp`, JS bindings, text layout, Canvas rasterising).
4. Content rebuild counts: does the playhead, a meter or a hover dirty the
   timeline content (`SceneItem::content_dirty_`)?
5. Waveforms: are peak columns cached per zoom level (`peak_source`), or
   recomputed/re-uploaded on scroll?
6. Meters: one `MeterItem` per strip at 60 Hz each, or one batched update;
   rate on a hidden window.
7. QML: 20 files with `Canvas`, 11 `Timer {}`; count Canvas repaints per
   second; candidates for `Shape`/`QSGGeometryNode`/`ShaderEffect`.
8. Bindings: QML profiler (`-qmljsdebugger`, `qmlprofiler`) top expensive
   bindings, Repeater/delegate creation on scroll, Loader churn.
9. Text: number of `Text` items updated per frame (counters, time codes).
Phase 2 fixes, decided from the ranking (expected, not committed): stop idle
rendering; split timeline layers further (ADR-0364's drag layer is the model);
cache waveform geometry per zoom; batch meters into one node; move hot Canvas
views to scene-graph nodes; throttle hidden windows.
Acceptance: section 1 numbers met, before/after table in each fix PR.

## 7. Tests  (tester)
- `ui/qt/tests/test_idle_no_frames.cpp`: offscreen window with the synthetic
  session, stopped transport: no content rebuild and no polish after settle,
  counted by events (no wall-clock wait; bounded by event-loop iterations).
- `ui/qt/tests/test_playhead_no_content_rebuild.cpp`: advancing the playhead
  N times dirties only the overlay layer.
- `ui/qt/tests/test_meter_batch.cpp` (if meters are batched): one update per
  tick for N strips.
- `tools/test-ui-profile.sh`: script smoke test (shellcheck, dry run).
Perf numbers themselves are not CI gates (machine-dependent); they are
reported in the PR and the research note. Labels: ui module label; nothing
`timing`-labelled is added.

## 8. QA  (tester)
Run the five scenarios before and after each fix PR on the reference machine;
check visually that meters, playhead, waveforms and plugin views look the same
(screenshots kept local, not committed).

## 9. Quality checks
No RT path. Review focus: no new timers, no busy redraws, layers release
nodes, no allocation per frame in `updatePaintNode` where avoidable. Files
under ~500 lines (split `timeline_scene.cpp` is done by
ui.automation_lane_scale's refactor PR; do not duplicate it).

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, ADR-0006, `brain/research/qt-shell-render-cost.md`
(earlier llvmpipe-only figures; this plan measures on a GPU).

## 11. Dependencies and order
PR 1 tooling + research note (P1, P2, P3) -> ADR-0365 with PR 2 (timeline
fixes: idle, layers, waveform cache) -> PR 3 (meters and mixer) -> PR 4
(plugin editor Canvas views). PR 2 starts after ui.automation_lane_scale's
refactor PR merges (both touch `timeline_scene*` and `scene_item.*`) and
avoids `edit_automation*.cpp`, `edit_controller.*` while that feature is open.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| P1 synthetic session + measure counters | ui-engineer | M | med | sonnet | perf/ui/measure | main | measure.cpp, main.cpp, scene_item counters, fixture generator |
| P2 profile script | ui-engineer | S | med | sonnet | perf/ui/script | main | tools/ui-profile.sh, tools/test-ui-profile.sh |
| P3 baseline + ranking | researcher | M | low | sonnet | perf/ui/research | P1, P2 | brain/research/ui-render-cost-2026-12.md |
| F1 timeline fixes + ADR-0365 | ui-engineer | L | med | sonnet | perf/ui/timeline | P3, lane-scale refactor | scene_item.*, timeline_scene*.cpp, peak_source.* |
| F2 meters/mixer | ui-engineer | M | med | sonnet | perf/ui/meters | P3 | meter_item.*, meter_model.*, strip QML |
| F3 Canvas views | ui-engineer | L | med | sonnet | perf/ui/canvas | P3 | Canvas QML files ranked in P3 |
| T tests + QA | tester | M | low | sonnet | per PR | each F | section 7, section 8 |

Risk med: a mistake slows or breaks a screen, not the engine or a take.
P2 is med (a tool) though S, so sonnet.
Integrator: ui-engineer of P1 for PR 1; author of each F for its PR.
PR titles: "UI render profiling: synthetic 40-track session, counters, baseline";
"Timeline render cost: no idle frames, layered rebuilds (ADR-0365)";
"Meters and mixer render cost"; "Plugin editor views off Canvas".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Reference machine? | The owner's desktop with its GPU driver; llvmpipe runs reported apart, never as the target. |
| Synthetic session size? | 40 tracks, 3 regions each, 3 automation lanes, 4 inserts, 2 sends. |
| Meters rate? | Keep 60 Hz while playing; 0 updates when silent and stopped. |
| Is CPU use per core or whole machine? | % of one core, from `/proc/self/stat`. |
| Perf as CI gate? | No; reported only. Event-count tests (section 7) gate. |
| Canvas replacement? | `QSGGeometryNode` item for curves updated per frame; `Shape` for static. |
| GPU timing unavailable? | Report CPU-side sync/render times and mark GPU time unverified. |

## 13. Done =
- [ ] contract PR merged (N/A: tooling seams only, ship in PR 1)
- [ ] PR 1 (tooling + baseline) merged; F PRs merged with before/after tables
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported; acceptance numbers of section 1 met or the gap recorded in ADR-0365
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
