# ADR-0272: Plugin response graphs: analytic models, a spectrum tap, telemetry layout 2 (protocol 95)

Status: Accepted (2026-11-16; plan `plugins.response-graphs`, slice A, the contract)

## Summary
Every native plugin editor will show a live graph of what the plugin does
(EQ curve with draggable nodes over a pre/post spectrum, dynamics transfer
curve with a level dot, GR meter and history). This ADR fixes the contract
those graphs stand on; it amends ADR-0057 (the telemetry region) and does
not replace it.
- **Analytic response off the audio thread.** `sonora/native/response.h`:
  `ResponseModel` (kind, frequency, transfer, nodes; harmonics, shape and
  decay follow in slice D) evaluates a `ParamSnapshot`, a copy of the
  parameter values, never live DSP state. `Processor::response()` returns
  null by default. It allocates nothing; the caller owns every array.
- **Who computes the curve:** a control thread (the plugin host's, or the
  engine's for an in-process native), through `publish_response()`
  (`response_curves.h`): curve 0 the sum, curve 1 the selected band, on
  fixed axes (128 log points 20 Hz-20 kHz; -60..0 dB). process() does not.
- **Telemetry layout 2:** the curves get their own seqlock (`curve_seq`) so
  they may have a writer other than the audio thread; each block gains a
  `spectrum_wanted` word and two SPSC rings (pre and post, mono sum, 2048
  floats). A version 1 reader refuses the region.
- **Nodes on the wire:** the model's drag handles (at most 16; kind band,
  threshold, knee or ceiling; x, y; the parameter indices driven for x, y,
  q and on) are published with the curves into the block and reach the
  client in `PluginTelemetry::nodes`, so an editor never guesses them from
  parameter keys.
- **Meter slots fixed:** 0 gain reduction, 1 input, 2 output, 3-7 per-band GR.
- **Spectrum on the engine's control thread:** Hann 2048, one real FFT, 96
  log bins 1/3 octave wide, rise at once, fall at 30 dB/s. Only for inserts
  a client watches (`plugin.graph.watch` / `.unwatch`).
- **Wire (protocol 95):** `PluginTelemetry` gains `spectrum_pre`,
  `spectrum_post` (0 or 96 dB values) and `gr_history` (at most 120, 4 s at
  30 Hz, kept by the engine); capability `plugin.graphs`.

## Context
ADR-0057 gave each insert a telemetry block of 8 meters and 2 curves of 128
points, written by process() under one seqlock. Processors that drew a
curve computed it inside process(), which is the wrong thread for work that
changes only when a parameter does, and nothing gave an editor a spectrum
or a history. The plan (`planning/plans/plugins.response-graphs.md`) asks
for curves that follow a parameter within a UI frame, spectra behind EQ
curves, and transfer curves with a live dot, at no audio-thread cost when
no editor is open.

## Decision
1. **The model is a pure function of a parameter copy.** It reads only the
   `ParamSnapshot` it is handed, so any thread may evaluate it while
   process() runs; the host's control thread keeps its own copy of the
   values it forwards and never reads the processor's. `ParamSnapshot::get`
   replaces a missing or non-finite value by the caller's fallback, and a
   model clamps to its table's ranges, so a curve is always finite. Nodes
   name parameter-table indices: a drag is an ordinary, undoable parameter
   edit (ADR-0011 §4.4), never hidden state.
2. **Curves have one writer each.** Layout 2 brackets every `set_curve`
   with `curve_seq`, separate from the meters' `seq`. A processor either
   publishes its curves from process() (the ADR-0057 way, kept until slice
   B moves it) or leaves them to the control thread; never both. A
   snapshot's `sequence` is meter frames plus curve publications, so a
   change in either is new to the throttle. Meters and curves are each
   consistent; the pair need not be.
3. **Meter slots.** 0 = GR dB, 1 = in dB, 2 = out dB, 3-7 = per-band GR.
   The engine builds the GR history (120 points) from slot 0 when the
   catalog says meter 0 is a `GainReduction`; a processor of ADR-0057's
   time that uses slot 0 for a level gets no history.
4. **The spectrum tap** (`contracts/plugin/.../telemetry_spectrum.h`). Two
   rings per block, 2048 floats each (a power of two, one FFT frame). The
   writer is process(), through `Telemetry::spectrum_pre/post`, and only
   while `spectrum_wanted` is set: one relaxed load per block when no editor
   looks, one copy per block when one does, never an FFT. A full ring
   overwrites its oldest samples; the writer never waits. Lapping is caught
   the seqlock way: the writer stores `claimed` before it touches a slot
   and `written` after, and a reader drops what it copied from a slot whose
   lap `claimed` shows was reused, and counts it lost. Region growth:
   16 blocks x 2 x 8 KB, about 280 KB per host process with the rest of the
   block.
5. **Who sets `spectrum_wanted`.** The engine, through the writable mapping
   it made the region with (`HostProcess::telemetry_block`), each time it
   forwards a frame: 1 for a watched insert, 0 otherwise. The region stays
   untrusted to the engine's reads (bounded, masked indices, non-finite
   samples read 0); the flag is the only word the engine writes.
6. **The engine's reader** (`engine/control/.../plugin_graphs.h`), on the
   control thread: `SpectrumAnalyzer` keeps the newest 2048 samples per
   ring, windows them (periodic Hann), runs `dsp::RealFft`, and sums the
   power of the FFT bins inside each of 96 log-spaced bands 1/3 octave wide
   (one bin for the lowest bands, narrower than a bin), scaled by Parseval
   so a full-scale sine reads 0 dB and pink noise reads flat. Rise at once,
   fall at 30 dB/s. A watched insert's throttle key mixes in the ring's
   progress, because an EQ publishes no meter and its sequence alone would
   not move.
7. **Wire.** Protocol 95 (reserved by the coordinator; 93 and 94 are other
   PRs'): three float lists appended to `PluginTelemetry`, refused when a
   spectrum is neither empty nor 96 long, a history is past 120, or a value
   is not finite. The codec moved to `plugin_telemetry_wire.cpp` so
   `wire.cpp` shrinks. `plugin.graph.watch` / `.unwatch` take the insert's
   model id in decimal; a session opened forgets every watch.

8. **Nodes (amendment of 2026-11-16, before merge).** Guessing a node's
   parameters from key suffixes failed for the passive EQ (`_boost` /
   `_atten`), the de-esser (`frequency` / `q`) and the limiter
   (`ceiling`). So `publish_response()` also writes `ResponseModel::nodes()`
   into the block (`set_nodes`, under `curve_seq`, at most
   `kMaxTelemetryNodes` = 16, a scribbled count refuses the read), and
   `PluginTelemetry` carries them after the history: kind (`PluginNodeKind`
   Band 0, Threshold 1, Knee 2, Ceiling 3, append-only, the same numbers in
   the SDK's `NodeKind` and the region's `TelemetryNodeKind`), band, x, y,
   `x_param`, `y_param`, `q_param`, `on_param` (`PluginParam::index`, -1
   none) and `active`. The engine drops a kind it does not know and makes an
   index past the catalog's parameters -1; the codec refuses more than 16, an
   unknown kind, a non-finite place and an index below -1. Still protocol 95.

## Not decided here
- The host's control-loop wiring of `publish_response()` and the per-processor
  models (slice B), the editor views (slice C), and harmonics, shape and
  decay (slice D).
- The measured cost of the ring copy at 64-frame blocks and of the region
  growth on host start: assumptions in the plan, measured by the researcher.

## Consequences
- Every host and engine of layout 1 refuses a layout 2 region and the
  reverse; they ship together.
- Each `Telemetry` embeds a private block, now about 17 KB, so a processor
  is that much larger; no allocation follows from it.
- The fake (`plugins/native/sdk/tests/fake_response.h`: one RBJ peaking band
  and a 4:1 compressor) is what slices B and C build against first.
- Tests: `plugin_telemetry_spectrum` (rings, wanted flag, layout refusal,
  two threads for TSan), `native_response` (model, published curves, tap,
  no allocation), `api_plugin_graphs` (wire), `plugin_graphs` (engine
  reader). Cross-links: ADR-0057, ADR-0011 §3.5 and §4.4.

## Amendment 2026-11-17: the publish hook between host and bundle

Slice A left `publish_response()` with no caller outside tests: a native
runs inside `sonora-plugin-host` as a DPF bundle, and the bundle exports
nothing but its format's entry points (lv2lint holds it to that), so the
host cannot reach the bundle's `ResponseModel`. The hand-over now runs the
way the telemetry block's does (`sonora_host_telemetry_take`, ADR-0057
amendment 2026-11-07):

- **Contract** (`contracts/plugin/include/sonora/plugin/response_hook.h`):
  the host executable exports
  `extern "C" void sonora_host_response_register(void* context, ResponsePublishFn publish)`,
  with `typedef int32_t (*ResponsePublishFn)(void* context, int32_t band)`.
  `publish` answers `kResponsePublished` (1), `kResponseUnchanged` (0) or
  `kResponseNone` (-1: no model or no block; the host stops calling).
- **Bundle** (`plugins/native/format`, `ResponsePublisher`): an instance
  that took the insert's block and whose `Processor::response()` is not
  null registers `ResponsePublisher::hook` from its constructor. A call
  copies the Bridge's sanitised values (atomics, plain units, the
  parameter-table indices the model reads), compares them bitwise with the
  last published copy, and only on a change, a new band, a new sample rate
  or the first call evaluates `publish_response()` into the block through a
  `Telemetry` of its own (bound, never offered), so curves 0/1 and the
  nodes have this one writer and the processor's Telemetry keeps the
  meters (decision 2). Value copies are sized at construction; a call
  allocates nothing and takes no lock.
- **Host** (`plugins/host`): `Chain::add` opens a `ResponseOffer` around the
  instantiation; the first registration wins (the first replica of a mono
  plugin, the one that took the block), later ones and any outside the
  window are refused. `Chain::control()` (the main loop's control pass,
  woken by the control word and at least every 100 ms idle) calls every
  hook after `Processor::control()`. The audio thread never calls it. The
  values come from the bundle, not from a host-side copy (decision 1
  allowed either): the host's are format-native (VST3 normalised), the
  Bridge's are already in plain units. A change reaches the curve one
  block plus at most one control pass after the host forwards it.
- **Band:** `Chain::set_graph_band(i, band)` sets what curve 1 shows; until
  a wire message carries the editor's selection it stays -1 (no curve 1).
- **Not decided here:** the per-processor `response()` overrides (slice B
  wires the natives to this hook); the band-selection message.
- **Tests:** `native_format_response` (a fake bundle behind the Bridge: a
  parameter change publishes, an unchanged table does not, no allocation)
  and `plugin_host_response_hooks` (registration window, first wins, the
  control pass, a `kResponseNone` hook dropped).
