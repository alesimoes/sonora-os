# Plan: ui.edit_render_quality - Edit window rendering: less work per change, sharp waveforms

Status: approved (ADR number: 0377, reserved by the coordinator in place of 0375)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-12
(No BACKLOG id exists yet; the coordinator adds the line. Slug used as item id.)

Owner report (2026-12-12, Portuguese): (3) Qt rendering is very heavy (CPU/GPU); (4) the waveform/curves on
the tracks are blurry.

## 1. Goal and user experience  (architect)

Architecture today (ADR-0006): custom scene-graph items, not QQuickPaintedItem. `SceneItem`
(`scene_item.cpp`) builds a `Scene` of `SceneRect`s in `updatePolish()` on the GUI thread
(`timeline_scene.cpp`), then `updatePaintNode()` copies every rect to a `QSGVertexColorMaterial` geometry
(6 vertices per rect, split in nodes of 10000 rects). A waveform is ONE RECT PER LOGICAL PIXEL COLUMN
(`timeline_scene.cpp:121-152`). No antialiasing, no textures, no DPR code anywhere in `ui/qt/src`
(grep `devicePixelRatio` returns nothing).

**Problem 3, heavy (CONFIRMED causes by reading; magnitudes UNMEASURED).**
- C1. Any selection change rebuilds everything: `session_model.cpp:207-212` sets `content = overlay = true`
  on a selection change, and `:237-241` marks EVERY item (timeline, all rulers, marker ruler, conductor
  rulers) content-dirty. So a click re-queries peaks, re-evaluates `std::pow` per column on gain clips
  (`draw_wave_lane`), recreates every ruler text node (`label_nodes` deletes and recreates all
  `QSGTextNode`s, `scene_item.cpp:103-128`) and re-uploads every vertex (`rect_group`), although only the
  selection outline and the playhead changed.
- C2. Scroll and zoom rebuild the whole scene per step: one wheel notch = one full rebuild of
  (visible tracks x columns x channels) rects plus a full vertex upload. A 1500 px timeline with 24 visible
  stereo tracks is about 72 k wave rects, 430 k vertices (arithmetic, not measured).
- C3. A drag calls `sync()` on every mouse move and marks content dirty (`:229-232`); polish coalesces
  per frame, but the work per frame is C1/C2.
- C4. Every `SceneItem` sets `setClip(true)` (`scene_item.cpp:152`), forcing a clip/scissor per item and
  breaking batching with neighbours. SUSPECTED cost; measure.
- C5. Idle redraw: the 60 Hz meter timer (`model.start(60)`) keeps scene-graph frames going whenever
  anything is dirty; whether an idle Edit window renders frames at all is UNVERIFIED (a frame counter test
  in R0 settles it).
- Not heavy: the playhead/insertion overlay is a separate node (correct, keep).

**Problem 4, blurry (CONFIRMED causes by reading; visual size UNMEASURED).**
- B1. Resolution gap between peak levels and sample view. `common/audiofile/include/sonora/peak_file.h:25`
  has `kPeakBase = 256` frames per level-0 bucket; `sample_view.h:29` `kSampleViewMaxFpp = 4`. For
  4 < fpp < 256 (a very common zoom) each peak bucket covers 1-64 pixel columns, so the waveform is a
  staircase of flat 1..64 px steps.
- B2. Boundary smear. `PeakFile::read` (`common/audiofile/src/peak_file.cpp:207-250`) takes buckets
  `floor(a/size) .. ceil(b/size)` and picks the coarsest level with `size <= fpb`. With an unaligned column
  and `size ~ fpb` that is 2-3 buckets, so each column's min/max is widened by up to a whole bucket on each
  side: the envelope is fatter and softer than the audio. Systematic, not random.
- B3. No device-pixel awareness. The scene works in logical pixels (`ViewState.width` from
  `QQuickItem::width()`, columns of width 1.0). At DPR 1.25/1.5/2 (`QT_SCALE_FACTOR` is already used by
  the screenshot path and `ui_compact_toolbar_*` tests, so DPR != 1 is a supported configuration) every
  column is 1.25..2 device pixels: blocky, with seams, and half the resolution the screen has. SUSPECTED
  for the owner's screen (DPR unknown; ask or measure `QGuiApplication::primaryScreen()->devicePixelRatio()`).
- B4. Curves: fades and the clip gain line are drawn as one 1-px-wide column per pixel with a
  `1.5 + |dy|` tall rect (`draw_fade_curve`, `:54-69`): non-antialiased stair-steps, not lines.
- B5. Any wave rect is `max(1.0, bot - top)` tall at fractional y with no AA: shimmering at scroll.

Target behaviour:
- Click/selection changes upload only the changed layer; waveforms are not rebuilt for them.
- Scroll rebuilds each visible region's columns once per step, no allocation, no text-node churn.
- At every zoom between sample view and full session the waveform follows the audio (no staircase, no
  widened envelope); on HiDPI, one column per DEVICE pixel; curves are continuous lines.
Out of scope: Mix window, meters, GPU backend choice, the MSVC/Windows build.
Acceptance: section 7 numeric budgets met; before/after pasted.

## 2. Design  (visual-designer)
N/A - no new look; curve thickness stays 1.5 logical px (the same visual weight), only its resolution
changes. If R5 is taken, a visual-designer glance at the strip waveform against `docs/` references.

## 3. Contracts and integrations  (architect + owner engineer)
No engine, protocol or session-format change. The peak FILE format is NOT changed (see Alternatives).
- ADR number: 0374 is taken by the navigation plan. This PR needs the NEXT free number from the
  coordinator ("reserve one when launching"; proposed 0375). If none is reserved, record the decisions as an
  amendment section in ADR-0006 and ADR-0096 in this PR.
- Seams: `Scene` gains `layers` (content: regions+waves, decor: selection/grid/drag, plus labels);
  `SceneItem` gets a `DirtyMask` (View, Document, Selection, Drag, Overlay) so each item says which it
  depends on; `ViewState` gains `double dpr = 1.0` set from `QQuickWindow::effectiveDevicePixelRatio()`.
  `PeakSource::peaks` keeps its signature; `PeakFile::read` keeps its signature (read-side behaviour only).
- `SampleSource` (existing, `sample_view.h:40`) gets a default-implemented
  `minmax(source, channel, first, frames_per_bucket, count, PeakPair*)` reducing PCM from memory.
Acceptance: `ctest -L audiofile` and `-L ui` build and pass.

## 4. DAW core  (rt-engineer)
N/A - no engine or RT path. `PeakFile::read` is called from the UI process only
(`grep -rn PeakFile` outside tests: `ui/qt/src/peak_source.*` only); the audio thread never reads it.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A.

## 6. UI  (ui-engineer)
- R0 measurement (first, lands first in the branch): a `SceneStats` struct filled by the build
  (`rects`, `wave_columns`, `peak_calls`, `text_nodes`, `vertices_uploaded`, `polish_count`) read through the
  existing `content()`; and an offscreen frame counter (`QQuickWindow::frameSwapped`) driven by processed
  events, not time. Baseline numbers for: click on a region, 1-notch scroll, 1 Ctrl+wheel zoom step, idle
  100 event-loop turns, drag of 10 moves; on the demo session of 24 stereo tracks.
- R1 dirty layers (C1, C2, C4): split `Scene` into layers and give each item a mask; selection touches the
  decor layer only; rulers depend on View+Document only; `label_nodes` reuses nodes when the label list is
  unchanged; `setClip(true)` replaced by clipping in geometry (rects are already clipped to
  `[0,width]`), kept only where measured to matter. Files: `scene_item.cpp/.h`, `timeline_scene.cpp`
  (885 lines: split `draw_wave_lane` and the curve code into new `timeline_waves.cpp` / `timeline_curves.cpp`
  in the same PR, as the code-structure rule requires), `session_model.cpp`.
- R2 peak read precision (B2): in `PeakFile::read` pick the level with `size <= fpb/2` when one exists and
  round bucket bounds to the nearest boundary (`round(a/size) .. round(b/size)`, at least one bucket), so
  the envelope is unbiased; test with a known impulse. Common/audiofile, read side only.
- R3 fine zoom (B1): for `kSampleViewMaxFpp < fpp < kPeakBase`, `FilePeakSource` (or a small
  `FinePeakSource` composed in front of it) answers from `SampleSource::minmax`; while the window is not
  `ready()` it shows the coarse peaks, never silence. Visible columns only.
- R4 HiDPI (B3, B4): the columns loop runs over `ceil(width * dpr)` device columns, rect width `1/dpr`,
  `fpp/dpr` per column; fades and gain line use device columns and a `1.5 logical px` thickness. Pixel-snap
  x to device pixels. `setViewport(w, h, dpr)`; the DPR change signal (`QQuickWindow::screenChanged`)
  marks View dirty.
- R5 (conditional, not started unless R0/R1 miss the budget): waveform as one triangle-strip geometry per
  lane (2 vertices per column instead of 6, no seams). Only with a new ADR amendment; otherwise defer.
Acceptance: section 7.

## 7. Tests  (tester)
Offscreen (`QT_QPA_PLATFORM=offscreen`), counts and pixels only, no wall clock:
- `ui_render_budget` (new, `ui/qt/tests/test_render_budget.cpp`): the R0 scenarios assert upper bounds
  on `SceneStats`: click on a region rebuilds 0 wave columns and 0 peak calls and creates 0 ruler text
  nodes; one scroll step rebuilds each visible lane once; 100 idle turns present 0 frames; a 10-move drag
  polishes at most 10 times. Bounds are set from the measured baseline and the budgets in section 9.
- `common/audiofile/tests/test_peak_file.cpp`: impulse at an unaligned frame widens no neighbour column by
  more than the rounding rule allows (fpb 256, 300, 1000, 4096); level choice unchanged for fpb < 512.
- `ui/qt/tests/test_file_peaks.cpp` extension and `test_fine_zoom.cpp` (new): at fpp 16 and 64 a pulse
  train of period 100 frames gives distinct columns (no run of identical min/max longer than 2 px);
  not-ready falls back to coarse, not silence.
- `ui_render_dpr` (new): at `QT_SCALE_FACTOR` 1, 1.5, 2 (as `ui_compact_toolbar_*` does) the wave rect count
  per lane equals `ceil(width*dpr)` and rect widths are `1/dpr`; a fade curve has no gap column.
- Existing: `test_file_peaks`, `test_edit`, `test_edit_hscroll`, `test_view_tools` stay green.
Local-ci: `sonora-ui` and the audiofile context (`common/`); paste `tools/local-ci.sh --dry-run`.
Acceptance: bounds met; before/after table in the PR.

## 8. QA  (tester)
Scenarios: demo session 24 stereo tracks; zoom through fpp 1 .. 100000 at DPR 1 and 2 watching for
staircase, seams, shimmer while scrolling; click and drag selections; record while rolling. Real frame
time and GPU/CPU use need the hardware: HANDED TO THE RESEARCHER (below). Screenshots not committed.

## 9. Quality checks
- RT audit: none (UI process). Sanitizers: micro build default; ASan/TSan for `FilePeakSource` changes
  (worker thread untouched, only the front composition).
- Budgets (offscreen, deterministic): selection click: 0 wave columns rebuilt; scroll step: rebuild
  bounded by visible columns, 0 heap allocations after warm-up (reused vectors); idle: 0 frames.
- File sizes: timeline_scene.cpp 885 lines splits as stated; no file past ~500 after.
- Reviewer focus: dirty-mask correctness (a missing bit means a stale screen: every mask has a test);
  DPR rounding; `PeakFile::read` boundary maths.
- Docs: ADR for the layers/DPR/fine-zoom decisions; ADR-0096 note.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`; UI context
`.claude/context/ui.md`.

## 11. Dependencies and order
One PR (rendering = problems 3 + 4). R0 first (its baseline is the evidence), then R1 / R2 / R3 / R4 in
parallel on separate files, R3 after R2 (shares `PeakFile::read` expectations).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| R0 stats + frame counter + baseline | ui-engineer | M | med | sonnet | rnd/r0 | origin/main | scene_item.*, test_render_budget.cpp |
| R1 dirty layers, split timeline_scene | ui-engineer | L | med | sonnet | rnd/r1 | rnd/r0 | scene_item.*, timeline_scene.cpp, new timeline_waves.cpp, timeline_curves.cpp, session_model.cpp |
| R2 peak read rounding | ui-engineer | S | med | sonnet | rnd/r2 | origin/main | common/audiofile/src/peak_file.cpp, test_peak_file.cpp |
| R3 fine zoom 4 < fpp < 256 | ui-engineer | M | med | sonnet | rnd/r3 | rnd/r2 | peak_source.*, sample_view.h, test_fine_zoom.cpp |
| R4 HiDPI columns and curves | ui-engineer | M | med | sonnet | rnd/r4 | rnd/r1 | timeline_waves.cpp, timeline_curves.cpp, scene_item.cpp, session_model_gestures.cpp |
| Review | code-reviewer | L | med | sonnet | - | feature branch | - |
Risk note: R2 touches common/audiofile, but only the read side of a file the UI alone reads, so it is
med, not high; if the implementer finds another consumer, re-grade to opus.
Why one PR for problems 3+4: both live in the same drawing code (`draw_wave_lane`, `rect_group`, the
`Scene` structure) and the same test harness; splitting would conflict on `timeline_scene.cpp` (the split of
that file is part of R1) and pay the ui gate twice. Navigation (1+2) is a different state machine
(`ViewState` writers) and different files, so it stays its own PR and lands first or in parallel; no file overlap
except `session_model.cpp`/`edit_controller.cpp` (different functions): rebase the later one.
Integrator: ui-engineer of R1.
Single PR title: "Edit window rendering: layered dirty updates, sharp waveforms at every zoom and DPR (ADR-0375)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Peak file format with finer levels | No: read PCM through `SampleSource` for fpp < 256 (no format change, no rebuild of existing .peak files, no storage-path risk) |
| `setClip(true)` removal | Replace by geometry clipping only where R0 shows a gain; keep otherwise |
| Strip geometry (R5) | Defer unless R0/R1 miss the budget |
| `SampleSource` window size/latency at fpp up to 256 (about 384 k frames per lane per 1500 px) | UNVERIFIED: researcher measures window load time and memory on the target USB stick; until known, cap fine zoom at fpp 64 and show coarse peaks above |
| Owner's real DPR and GPU/CPU numbers | UNVERIFIED: researcher runs `QSG_RENDER_TIMING=1`, `perf top` and the screen DPR on the target hardware before/after; the offscreen counters are the gate, hardware numbers go in the PR as information |
| Idle redraw (C5) | Settled by the R0 frame counter; if non-zero, find the dirtying source before R1 |

## 13. Done =
- [ ] ADR number reserved and the ADR in the PR and in `brain/INDEX.md`
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR), baseline and after tables pasted
- [ ] QA scenarios done; hardware numbers requested from the researcher
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
