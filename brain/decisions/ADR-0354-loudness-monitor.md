# ADR-0354: AS-LOUDNESS, a complete loudness and stereo monitor

Status: accepted (owner request, 2026-12-01)
Plan: `planning/plans/loudness-monitor.md`
Note (owner, 2026-12-04): the `AS-` names were retired; the window is now "Sonora Loudness" (`.claude/rules/design-faceplates.md`).

## Summary

AS-LOUDNESS turns the master-only loudness overlay (LoudnessScreen.qml,
loudness_model, state layout 12) into its own window with the feature set of
a broadcast loudness/stereo monitor: goniometer, correlation needle with
history, loudness histogram, dynamics-over-time graph, visual alarms. It
can watch any one strip (master, bus or track) at a time. Contracts:
**state layout 14, protocol 120, ADR-0354**. Layout 13 and protocol 119 are
deliberately left free for the click-strip work (no `click-strip` branch on
origin on 2026-12-01; open PRs reserve protocol 114-116; main is at 118).

## Context

Main publishes the master's loudness (momentary, short-term, integrated,
LRA, true peak) and stereo readings (correlation, L/R and M/S balance,
layout 12, commit 49fd94c18). There is no sample-level stereo data on the
wire, so no goniometer is possible; no per-strip loudness; the screen is an
overlay of the Mix window.

## Decision

1. **One monitor tap, switchable.** The engine runs exactly one extra
   loudness meter + stereo-image meter + scope writer, on a selected strip's
   post-fader (post-pan) signal. The master keeps its own always-on meter
   (layout 12 fields unchanged). Selection is a command
   `SetLoudnessMonitorSource{kind: off|master|bus|track, strip_id}`
   (protocol 120). Off is the default and costs nothing. Selecting a strip
   resets the tap's integrated/LRA gates (control thread posts a reset flag;
   the audio thread clears preallocated state).
2. **Scope ring.** A new state-block region `ScopeRing` (layout 14):
   8192 stereo float pairs (64 KiB), written by the audio thread decimated
   by an integer factor so the rate is about 12 kHz (factor 4 at 48 kHz, 8 at
   96 kHz; chosen at session creation; decimation is plain sample picking
   after nothing, no filter: a goniometer shows the shape, aliasing is
   irrelevant to the figure). It is an overwrite ring, single producer,
   any reader: `std::atomic<uint64_t> write_count` (release after the
   pairs), the reader takes count (acquire), copies the latest N <= 2048
   pairs, re-reads count and discards pairs that were overwritten in the
   meantime. The writer never waits for the reader. Also published:
   `source_kind`, `source_id`, `decimation`, `sample_rate`, and a
   `generation` that changes on source switch (the UI clears persistence).
3. **Tap readings** go in a `MonitorTap` block next to the ring: the same
   fields as the master loudness block plus correlation, L/R and M/S
   balance, through the existing seqlock/meter publish path.
4. **RT path** does only: a pointer to the selected strip's post-fader
   buffer (set by the control thread through an atomic index into a
   preallocated table), the K-weighting/true-peak/correlation DSP already in
   `common/dsp` on preallocated state, and copying pairs into the ring. No
   allocation, lock, log or syscall. A strip deleted while selected: the
   control thread switches the tap to off before the strip's buffers are
   released (same ordering as strip removal today).
5. **Engine offline**: the UI sees a stale `write_count`/heartbeat, draws the
   scope decaying to empty and the figures as "--", alarms off. No error popup.
6. **UI-only analysis.** Correlation ballistics (integration 300 ms, needle
   + 60 s history trace), histogram (short-term loudness 0.5 LU bins over
   the integrated window), dynamics graph (short-term and running LRA over
   time) and alarms are computed in the UI from the readings, at the UI
   frame rate. Alarms: integrated over target + tolerance, true peak over
   ceiling (latched until reset), correlation below threshold (default 0)
   for N seconds (default 3). Visual only, no sound. Thresholds persist in
   the user settings, not the session.
7. **Window.** `LoudnessMonitorWindow.qml`, a movable/resizable top-level
   like MixAssistantWindow, opened from the Window menu, the master strip's
   meter and any strip's context menu ("Loudness monitor"), which also
   selects the source. The old overlay becomes an entry point to the window.
8. **Look**: one AS- faceplate (dark panel, engraved labels, LED-segment
   figures, needle meter) built from the existing faceplate components; own
   name only, no maker reference (design-faceplates.md).

## Rationale

- One tap bounds the cost: about one loudness meter (two biquads, 4x true
  peak oversampler) per session, measured by the master meter today; N taps
  would scale with strips for a screen the user can only look at one of.
- The overwrite ring fails safe: a slow or absent UI can never stall the
  audio thread, and the worst outcome is a dropped scope frame. A real
  SPSC queue with back-pressure would make the audio thread's work depend on
  the UI.
- UI-side analysis keeps the contract small and the RT path unchanged for
  everything that only needs ~10 Hz readings.

## Consequences

- State block grows by about 66 KiB; layout 14 readers of layout 12 fail the
  version check at connect, as today (loud failure at start-up).
- Anyone adding protocol 119 / layout 13 later (click-strip) lands in the
  gap; if click-strip merges first with 119/13 nothing changes; if it took
  120/14 the second to merge renumbers (coordinator resolves).
- Recording is untouched: the tap reads the post-fader buffer and writes
  only to the state block.

## Alternatives rejected

- **A tap per strip, always on**: cost grows with the session for data
  nobody sees; rejected.
- **Scope over the command socket (UI requests sample blocks)**: adds
  latency and a request path that the engine must service; the state block
  is already shared memory; rejected.
- **Goniometer computed in the engine (published as an image/density
  grid)**: moves drawing policy into the engine and fixes resolution;
  rejected.
- **Histogram/LRA history kept in the engine**: needs growing storage or a
  second ring for a UI-only view; the model already keeps the history.

## Unverified

- Assumption: 12 kHz pairs and 2048 pairs per frame are enough for a dense
  figure at 60 fps and Qt's Canvas/QSGGeometry draws 2048 points under 2 ms
  on the reference machine. Measurement (researcher): render time per frame
  of 2048 points with decay on the reference box and on an iGPU.
- Assumption: the extra tap costs under 1% of one core at 48 kHz/64 frames.
  Measurement: engine CPU with tap off vs on a track, same session.
