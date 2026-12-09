# UI render cost: baseline and ranking (2026-12)

Plan: `planning/plans/ui.render_performance.md`, task P3. Instruments: #1302
(`tools/ui-profile.sh`, `--synthetic-session`, `render_counters`, `--measure`).
Code reads are at main `c3d3f620c`.

## What was measured, and on what

- Machine: the dev host, 16 logical CPUs, Linux 7.0.0-44. Container
  `sonora-ui:trixie`, Xvfb 1920x1080x24, Qt Quick on OpenGL via **llvmpipe**
  (LLVM 19.1.7, 256 bit), a CPU rasteriser. Synthetic session, 40 tracks,
  synthetic audio only (fake engine), `--meter-hz 60` (what `ui-profile.sh`
  passes), 20 s per scenario, one run each (no repeat, so variance is unknown;
  the idle baseline run twice gave 1250 and 1246 frames and 215 and 243 % CPU).
- **llvmpipe is not a GPU.** Every "llvmpipe" CPU figure below is the cost of
  rasterising a full 1920x1080 frame in software. On a real GPU that work moves
  to the GPU and the CPU number will be far smaller. Nothing here was measured
  on a GPU; the GUI-thread and render-thread (CPU-side) numbers are the ones
  likely to transfer. Open: re-run with
  `tools/ui-profile.sh --native BIN --perf` on a real GPU session.
- Per-thread figures for the experiments below come from `/proc/PID/task/*/stat`
  deltas over a 10 s window (a scratch script, not in the tree), grouped by
  thread name. `ui-profile.sh` prints its own per-thread table for the 20 s
  interval.

## Baseline (ui-profile.sh, 40 tracks, llvmpipe)

| Scenario | frames/20 s | frame p50 / p99 ms | render p50 / p99 ms | CPU % of a core | content / overlay rebuilds |
|---|---|---|---|---|---|
| idle | 1250 (62.5 fps) | 15.9 / 17.6 | 0.52 / 0.75 | 215 (rerun 243) | 0 / 0 |
| play-edit | 1272 | 15.9 / 19.9 | 0.65 / 1.13 | 226 | 0 / 10168 |
| play-mix | 1009 | 19.3 / 29.5 | 3.47 / 10.0 | 300 | 0 / 8072 |
| drag | 2146 | 9.9 / 14.2 | 0.63 / 1.28 | 385 | 10192 / 10192 |
| scroll | 544 | 25.9 / 321 | 1.30 / 1.98 | 187 | 4104 / 4104 |
| zoom | 570 | 20.4 / 312 | 0.97 / 1.59 | 194 | 4552 / 4552 |

Per-thread CPU (% of a core, from the `--measure` output): idle 199 llvmpipe /
41 render thread / 3 GUI; play-edit 186 / 29 / 11; play-mix 203 / 82 / 15;
drag 308 / 59 / 17; scroll 75 / 19 / **92 GUI**; zoom 80 / 18 / **96 GUI**.
Rebuild counts are summed over four scene-item rows (TimelineItem,
MarkerRulerItem, RulerItem, ConductorRulerItem); RulerItem and
ConductorRulerItem each show about 3 per frame, the other two 1 per frame.

## Why the idle UI renders at 62 fps (measured)

Answer: **the 60 Hz meter tick calls `update()` on every visible `MeterItem`
every tick, unconditionally, so the scene graph renders a frame every tick,
and Qt Quick's OpenGL renderer repaints the whole 1920x1080 window each frame.**

Chain, with the code:

1. `ShellModel::tick()` (`ui/qt/src/shell_model.cpp:632`) runs on a
   `Qt::PreciseTimer` at `1000/hz` ms: 16 ms = 62.5 Hz. The measured GUI tick
   interval p50 is 15.88 ms, equal to the frame interval p50 15.95 ms.
2. It calls `feedMeter()` for each attached meter (92 attached; the 18 that
   are visible are fed, `shell_model.cpp:261`), and `MeterItem::feed()`
   (`meter_item.cpp:82`) always ends in `update()`, even when the ballistics
   did not move (silence, or a held value). There is no change check.
3. One dirty item makes Qt schedule a frame; the render thread syncs
   (0.04 ms), renders (0.5 ms CPU side) and swaps. The cost is the
   rasterisation of the whole window: about 39 ms of llvmpipe CPU per frame
   (243 % / 62.5 fps), spread over 16 llvmpipe threads.

Experiments (idle, 20 s, same session; frames = swaps in the interval):

| Variant | frames | fps | CPU % of a core | main threads (10 s ticks of 10 ms) |
|---|---|---|---|---|
| `--meter-hz 60` | 1246 | 62 | 243 | llvmpipe 2089 / render thread 516 / GUI 34 |
| `--meter-hz 10` | 204 | 10 | 35.5 | llvmpipe 269 / pooled 111 / update 63 / GUI 38 |
| `--meter-hz 1` | 21 | 1 | 4.0 | update 63 / disk 49 / llvmpipe 29 / GUI 6 |
| `--no-meters` (`hideMeters`) | 38 | 1.9 | 7.6 | llvmpipe 55 / GUI 9 / render thread 9 |

Frames and CPU scale with the meter rate almost exactly (one frame per tick,
about 3.5 to 3.9 CPU-percent per fps), and hiding the meters removes 97 % of
the frames and 97 % of the CPU. Nothing in the idle path rebuilds scene items:
content, overlay, polish and paint-node counters are all 0, and the CPU-side
GUI cost of the tick is 0.16 ms p50. The cost is not "the meters are expensive
to compute", it is "something dirty each tick forces a full-window repaint".

Not the cause (measured or read):
- Scene-item rebuilds: 0 in idle.
- QML `Timer {}` (11 in `ui/qt/qml`): the always-on ones are slow (250 ms
  NotificationLayer; SpectrumAnalyzer 250 ms only with frames; GoniometerView
  16 ms only when `visible && live`). None runs at 60 Hz in the main window,
  and with meters off the frame rate falls to 1.9 fps.
- Canvas repaints: only on `requestPaint()`; with meters off the frame rate is
  1.9 fps, so no idle Canvas animates at frame rate.

Residual 1.9 fps (38 frames / 20 s) with meters off: not identified.
A candidate that matches the rate is `RecordButton.qml:41`, a 500 ms repeating
Timer (`running: r.ready && !r.recording && !r.steady`), i.e. 2 Hz, but I did
not confirm the button is in that state in the synthetic session. Other
candidates: the 15 Hz state refresh (`kStateEvery = 4`) emitting text changes,
the `NotificationLayer` tick. The plan's idle acceptance is 5 or fewer frames
in 20 s, so this residual also needs fixing; open question.

`main.cpp:128` already drops the meter tick to 30 Hz when the rasteriser is
software and `--meter-hz` is not given; `ui-profile.sh` passes 60 on purpose,
so the table above is the 60 Hz case, not what a user on llvmpipe gets by
default.

## Ranking of costs

Ranked by what a fix buys, for the measured scenarios. CPU is on llvmpipe; on
a GPU the first rows shrink and the GUI-thread rows stay.

1. **Full-window repaint per meter tick (idle and every playing state).**
   About 200 of the 215 to 300 % in idle, play-edit and play-mix. The fix is
   at the source: `MeterItem::feed()` calls `update()` only when the drawn
   rectangles would change (ballistics not at rest, value moved by a pixel),
   and a hidden or covered window gets no tick. Predicted from the
   experiments: idle goes to the `--no-meters` row (7.6 %, 38 frames) while the
   engine is silent. Batching meters into one node does not remove the
   repaint; not updating does. Hypothesis for playback with real signal:
   meters change every tick anyway, so a floor of one frame per tick remains
   and the lever is the cost of that frame (rows 2 to 4).
2. **Timeline rebuild on the GUI thread (scroll, zoom).** GUI thread at 92 to
   96 % of a core, 544 and 570 frames in 20 s (27 to 28 fps), frame p99 of 312
   to 321 ms (stalls), 4104 and 4552 content rebuilds. This is CPU-side and
   will transfer to a GPU. Not profiled per function: `perf` is not in the
   container and `--perf` needs `--native`, so which of waveform peaks, text
   layout or geometry dominates is unmeasured (plan items 3 and 5 stay open).
3. **Mixer window while playing (play-mix).** Render p50 3.5 ms / p99 10 ms
   (7x the idle render time), render thread 82 % of a core, 50 fps (1009
   frames), CPU 300 %. The CPU-side render cost grows with the mixer's item
   count (strips, 92 meters attached, text), so it will probably transfer to
   a GPU. Which items dominate is not determined.
4. **Drag (timeline edit).** 107 fps (2146 frames), 385 %. The timeline's
   content and overlay rebuilds are 1274 each per 20 s while 2146 frames were
   swapped, so the drag layer (ADR-0364) is not the only frame source here
   (meter tick plus drag events); cost is again full-frame rasterisation.
5. **Playhead / overlay rebuild during playback.** One overlay rebuild per
   frame on the timeline and marker ruler (3 on each ruler) and zero content
   rebuilds: the layering from ADR-0364 holds. play-edit costs 226 % against
   idle 215 to 243 %, so playback adds nothing measurable beyond the meter
   tick here. Cheap; keep.
6. **Plugin editors in Canvas: not measured.** 20 QML files use `Canvas`
   (BandStrip, CurveView, DecayView, FacePanel, FadeCurvePreview,
   FrequencyResponseView, GainReductionHistory, GraphNode, HarmonicsView,
   ShapeView, SpectrumAnalyzer, TransferCurveView, ToneMatchReference,
   LoudnessScreen, NotificationIndicators, PhoneListenWindow and
   loudness/{CorrelationNeedle, DynamicsGraphView, GoniometerView,
   LoudnessHistogramView}) with 93 `requestPaint` references. The synthetic
   session opens no plugin editor, so no number exists. What the code says:
   GoniometerView repaints from a 16 ms timer while visible and live,
   SpectrumAnalyzer from a 250 ms timer, FaceVu and CorrelationNeedle have
   `Behavior on rotation` animations (90 to 120 ms). Canvas rasterises on the
   GUI thread by default (QPainter, then upload), so treat it as a GUI-thread
   cost per open editor, not yet quantified. It needs a `--profile` scenario
   that opens an editor with synthetic telemetry (follow-up to the P2 driver).

## Unverified and open

- Everything on a real GPU. The llvmpipe frame cost (about 39 ms CPU) is a
  property of the software rasteriser.
- `QSG_VISUALIZE` overdraw/batches/changes/clip (plan item 2) and the QML
  profiler (items 7, 8): not run.
- Per-function CPU (`perf`, plan item 3): not available in the container.
- Waveform peak caching on scroll (item 5): not examined.
- Single runs; no repeat variance except the idle baseline.
- The 1.9 fps residual with meters off (above).
- That a silent meter's `update()` is wasted is read from `meter_item.cpp` and
  fits the rate/CPU scaling, but no run changed that code.

## Reproduce

    tools/ui-profile.sh --build idle            # builds build-ui-container, queued
    tools/ui-profile.sh all                     # the baseline table
    # experiments: the container command of ui-profile.sh with
    # --meter-hz N or --no-meters appended to the sonora-ui arguments.
