# ADR-0377: Edit window rendering: dirty layers, device-pixel waveforms, fine zoom from samples

Status: Accepted (ui-engineer, 2026-12-12; plan `planning/plans/editor-render-quality.md`).
Amends ADR-0006 (scene items) and ADR-0096 (the gap above the sample view) by reference.

## Summary

The timeline scene is three rectangle layers (under the waves, the waves,
over the waves) plus labels; the waves layer is rebuilt only when the
document, the view, a moved drag or a peak arrival changes, never for a
selection. `SessionModel::sync` reports what changed as a mask of
`DirtyBit`s and each scene item rebuilds only the layers drawn from those
bits; the rulers depend on the view and the document alone. Text nodes are
not recreated when a layer's labels are unchanged. Waveforms, fades and the
clip gain line are drawn one column per device pixel
(`QQuickWindow::effectiveDevicePixelRatio`). `PeakFile::read` rounds a
column's edges to the nearest bucket boundary on a level with at least two
buckets per column instead of widening by a bucket each side. Between the
sample view (4 frames a pixel) and 64 frames a pixel the waveform is
reduced from the samples (`FinePeakSource` over `SampleSource`); the peak
file format is unchanged. Counters in `render_counters.h` measure all of it,
and `ui_render_budget` bounds them.

## Context

Owner, 2026-12-12: the Edit window is heavy on CPU/GPU and its waveforms and
curves are blurry. Reading the code found: every selection change rebuilt
every scene item (all rulers included), re-reading every peak and
re-uploading every vertex; a waveform was one rectangle per logical pixel,
so at a device pixel ratio above 1 it had half the screen's resolution; the
peak read widened each unaligned column by up to a bucket each side; and for
4 < fpp < 256 every column was a slice of one 256-frame bucket, a staircase.

## Decision

1. **Layers and stats.** `Scene` holds `rects` (lanes, grid, bodies,
   automation), `waves` (waveform columns), `top` (fades, gain line,
   outlines, ranges, crossfades, comp tints, sample curve, pencil preview) and
   `labels`, drawn in that order, and `SceneStats` (wave columns, peak calls).
   What a drag holds (a moved copy and its ghost, loop copies, a trim or fade
   in the hand) is drawn whole into `top`, body then waveform then decor per
   region, so it covers the waveforms under it.
   `build_timeline_scene(..., waves=false)` keeps `out.waves` and reads no
   peak. The sample curve lives in `top`: it is a few columns from memory,
   and its "loading" label belongs with the labels.
2. **Dirty masks.** `DirtyBit` (`scene_dirty.h`): View, Document,
   Selection, Drag (a drag that has moved), Edit (mode, grid), Lane, Peaks,
   Gesture (a press or release before any move). `SceneItem::markDirty(mask)`
   sets content-dirty when `mask & contentDepends()` and waves-dirty when
   `mask & waveDepends()`. Timeline: content all bits, waves
   View|Document|Drag|Peaks. Rulers: View|Document. `markContentDirty()` is
   every bit (size, format, session, missing sources).
   `setClip(true)` stays: its cost was not measurable offscreen, and the plan's
   default keeps it until a hardware measurement says otherwise.
3. **Device pixels.** `ViewState::dpr`, read by each `TimelineItem` from its
   own window (re-read on `ItemDevicePixelRatioHasChanged` and a scene
   change) and passed to `SessionModel::buildTimeline` for that build; no
   shared state, the controller's view untouched.
   Columns are `1/dpr` wide on device-pixel boundaries, `fpp/dpr` frames each;
   fade and gain curves use the same columns, joined column to column, still
   1.5 logical px thick.
4. **Peak read.** Level: the coarsest with `size * 4 <= fpb / 2` (unchanged
   for fpb < 2048 except that 1024..2047 now reads level 0). Bounds:
   `round(a/size) .. round(b/size)`; a column narrower than a bucket takes
   the bucket holding its centre. Read side only; the file is unchanged.
5. **Fine zoom.** `FinePeakSource(coarse, cache, samples, dpr)`: when the
   logical zoom (device-column frames x dpr) is in `(kSampleViewMaxFpp, 64]`
   it answers from `FineWaveCache`, else, or while a block loads or cannot be
   read, from the peak files, never silence. The cache (one per
   SessionModel) holds min/max pairs per 4 frames in aligned 65536-frame
   blocks keyed by (source, block), read on its own worker through
   `SampleSource::block_reader` (the file is located on the GUI thread, read
   on the worker). A block the current build touched is never evicted (the
   256-block capacity is exceeded instead), so two clips of one source far
   apart, or more sources than the sample window's 16, load each block once
   and then stay idle; it does not share the sample view's single window.

## Consequences

- A click rebuilds the timeline's decor once, no waveform, no ruler; a scroll
  or zoom step rebuilds each item once. Idle rebuilds nothing (the 60 Hz
  meter cost of research/ui-render-cost-2026-12.md is a separate matter).
- At dpr 2 the waveform has twice the columns and peak work: the price of
  using the screen's resolution.
- The fine-zoom cache costs about 128 KB per mono block (256 KB stereo); a
  screen of 24 stereo tracks at 64 fpp needs roughly 50-75 blocks.

## Alternatives

- Finer levels in the peak file: rejected, it changes the storage format and
  forces a rebuild of every existing `.spk`.
- One triangle-strip geometry per lane (2 vertices a column): deferred (plan
  R5) until the counters or a hardware measurement say the rects miss the
  budget.
- Antialiased line geometry for curves: deferred with R5; device columns
  already remove the logical-pixel stairs.

## Unverified

Real frame time, GPU/CPU use and the owner's screen DPR need the target
hardware (`QSG_RENDER_TIMING=1`, `perf top`); the offscreen counters are the
gate. The load time of a 64-fpp sample window from the USB stick is
unmeasured, hence the 64 cap.
