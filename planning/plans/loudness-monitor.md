# Plan: loudness-monitor - AS-LOUDNESS, complete loudness and stereo monitor

Status: approved by owner request 2026-12-01
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-01
ADR: `brain/decisions/ADR-0354-loudness-monitor.md` (binds every slice).

## 1. Goal and user experience  (architect)
The user opens AS-LOUDNESS (Window menu, master meter click, or a strip's
context menu "Loudness monitor"). A movable, resizable window shows, for the
selected source (Master default; any bus or track; selector at the top):
goniometer with persistence and correlation guide lines; correlation needle
(-1..+1) with a 60 s history trace; integrated figure, momentary/short-term
bars, LRA, true peak, L/R and M/S balance (existing); loudness histogram;
dynamics graph (short-term and LRA over time); alarm LEDs (over target, TP
over ceiling, correlation < threshold for N s). Reset clears gates/history.
Engine offline: figures "--", scope decays to empty, alarms off.
Out of scope: sounds, multiple simultaneous monitors, surround, export.
Acceptance: section 8 scenarios pass.

## 2. Design  (visual-designer, inside slice C)
AS- hardware look from the existing faceplate components (FaceplateView,
FaceplateRack, MeterBar, LED figures): dark panel, engraved labels, needle
meter, LED alarm row. Own names only; no brand, model number or logo.
Deliverables: spec in `docs/design/as-loudness.md`; QML components in slice C.
Acceptance: review against `.claude/rules/design-faceplates.md`.

## 3. Contracts and integrations  (architect + rt-engineer, slice A1)
- `contracts/api/include/sonora/api/scope_ring.h` (new): `ScopeRing`
  (8192 float pairs, `std::atomic<uint64_t> write_count`, `generation`,
  `decimation`, `sample_rate`, `source_kind`, `source_id`) and the reader
  helper `copy_latest(const ScopeRing&, Pair* out, size_t max) -> size_t`
  (re-checks count, drops overwritten pairs). Header-only, no platform include.
- `state_block.h`: `kStateLayoutVersion = 14`; add `MonitorTap` (loudness
  fields as master + correlation, L/R, M/S) and `ScopeRing` at the end.
- `messages.h`: `kProtocolVersion = 120`; `SetLoudnessMonitorSource{kind,
  strip_id}` + `ResetLoudnessMonitor{}`; wire encode/decode.
- Fake: a test writer filling the ring with a known signal.
Reserved numbers: ADR-0354, protocol 120, layout 14 (119/13 left for
click-strip; main is 118/12; open PRs hold 114-116).
Acceptance: `contract_scope_ring` test (wraparound, overwritten-reader drop,
static_assert layout size/alignment, lock-free atomic) and wire round-trip test.

## 4. DAW core  (rt-engineer, slice A2)
Paths: `engine/core/monitor_tap.{h,cpp}` (new), its wiring in the master/
strip process loop, command handler for the two messages.
- Preallocated table of strip post-fader buffer pointers; atomic selected
  index; reset flag. Audio thread: run loudness + stereo_image DSP on the
  selected buffer, copy every Nth pair into the ring, publish readings.
- Strip removal switches the tap off before freeing buffers.
- Decimation fixed at session creation (round(sr/12000), min 1).
RT test first: `engine_monitor_tap_rt` under RTSan (no alloc/lock), source
switch mid-stream, removed strip, off = no writes.
Acceptance: `ctest -L engine -R monitor_tap` green, RTSan clean.

## 5. Plugins, DSP, host
N/A - reuses `common/dsp` meter.h, stereo_image.h, loudness meter unchanged.

## 6. UI  (ui-engineer, slice B models; slice C QML)
Models, `ui/qt/src/loudness/` (each < 500 lines, one domain):
- `scope_reader.{h,cpp}`: reads ScopeRing via `copy_latest`, detects
  generation change and staleness.
- `goniometer_geometry.{h,cpp}`: pure: (L,R) -> (x=(R-L)/sqrt2,
  y=(L+R)/sqrt2), auto-scale, persistence decay buffer.
- `correlation_ballistics.{h,cpp}`: 300 ms integration, 60 s history.
- `loudness_histogram.{h,cpp}`, `dynamics_history.{h,cpp}`: from the
  short-term history `loudness_model` keeps (extract it to
  `loudness_history.{h,cpp}` if loudness_model.cpp would pass 500 lines;
  refactor commit separate from feature).
- `loudness_alarms.{h,cpp}`: thresholds, hold time, TP latch; settings.
- `monitor_source_model.{h,cpp}`: strip list, sends SetLoudnessMonitorSource.
QML (slice C), `ui/qt/qml/loudness/`: `LoudnessMonitorWindow.qml`,
`GoniometerView.qml` (QQuickItem/QSGGeometry via a small C++ item
`goniometer_item.{h,cpp}` owned by slice C), `CorrelationNeedle.qml`,
`LoudnessHistogramView.qml`, `DynamicsGraphView.qml`, `AlarmLedRow.qml`,
`MonitorSourceSelector.qml`, `AsLoudnessFaceplate.qml`; LoudnessScreen.qml
becomes an entry/compact view; menu + strip context entry.
Acceptance: window opens/moves/resizes; source switch updates all views.

## 7. Tests  (tester)
- A1: `contract_scope_ring`, wire round-trip (label contracts).
- A2: `engine_monitor_tap_rt` written FIRST (label engine, RTSan).
- B: `ui_goniometer_geometry` with known signals: mono -> vertical line
  (x=0), L-only -> 45 degree line, R-only -> -45 degree, out-of-phase ->
  horizontal line (y=0), uncorrelated noise -> cloud (both axes' spread
  within 30% of each other); `ui_correlation_ballistics` (step response,
  history length), `ui_loudness_histogram`, `ui_dynamics_history`,
  `ui_loudness_alarms` (hold time by injected clock, no wall-clock),
  `ui_scope_reader` (stale/offline, generation reset). Label ui.
- C: QML test `tst_loudness_monitor_window` (opens, source selector,
  offline "--"). Every target wired into the label function.

## 8. QA  (tester)
Pink noise mono on a track -> vertical goniometer, correlation +1; invert one
channel -> horizontal, correlation -1, alarm after 3 s; switch Master/bus/
track; delete the monitored track; stop the engine (offline); TP over ceiling
latches until reset. Screenshots not committed.

## 9. Quality checks
RTSan + rt-safety-auditor on A2 (opus tier review). TSan on scope ring
reader/writer test. CPU measurement tap off/on (ADR-0354 Unverified, to
researcher). No file past ~500 lines. Docs: `docs/user/loudness-monitor.md`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; CLAUDE.md RT rules.

## 11. Dependencies and order
A1 (contract PR, small, merged first) -> A2, B, C in parallel from A1's
branch -> integrator -> one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A1 contract | rt-engineer | M | high | opus | loud-contract | origin/main | contracts/api/** (scope_ring.h, state_block.h, messages.h, wire), contracts tests |
| A2 engine tap | rt-engineer | M | high | opus | loud/engine | loud-contract | engine/core/monitor_tap.*, engine process/command wiring, engine tests |
| B UI models | ui-engineer | L | med | sonnet | loud/models | loud-contract | ui/qt/src/loudness/**, ui/qt/src/loudness_model.*, ui/qt/tests/loudness_*, ui CMake for these |
| C window+faceplate | ui-engineer (+visual-designer spec) | L | med | sonnet | loud/qml | loud-contract | ui/qt/qml/loudness/**, ui/qt/src/goniometer_item.*, LoudnessScreen.qml, menu/strip-context QML, docs/design/as-loudness.md, docs/user/loudness-monitor.md |
C binds to B's model API through the property names fixed in section 6
(C uses stub QML properties until B lands on the feature branch).
Integrator: ui-engineer (sonnet) merges A2, B, C into `loud-feature`.
Single PR title: "AS-LOUDNESS: loudness and stereo monitor window, goniometer, per-strip tap (ADR-0354)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| click-strip takes 120/14 first | second to merge renumbers; coordinator decides |
| Point rendering too slow | cap 2048 pairs/frame, drop to 1024 on iGPU (researcher measures) |
| Tap CPU on dense sessions | single tap only; off by default |
| Alarm thresholds per session or user | user settings |
| Ui CMake shared between B and C | B owns ui CMake edits; C sends its file list to the integrator |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
