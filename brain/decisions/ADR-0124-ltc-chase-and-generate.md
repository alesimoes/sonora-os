# ADR-0124: LTC chase and generate

Status: accepted (architect, 2026-11-09)

## Summary
LTC (SMPTE 12M linear timecode, an 80-bit biphase-mark signal carried as audio) gets its own module `drivers/ltc`, separate from the MIDI surfaces. A pure codec (decoder fed samples, encoder filling samples) and a control-thread chase/generate driver sit behind two small interfaces, `LtcSampleSource` and `LtcSampleSink`. The ring hand-off to the audio thread is `LtcTap` (§7); `engine/sync` taps it after the session's callback and the Sync window sets it over protocol 97 (amendment of 2026-11-15). No session format change.

## Context
MTC (ADR-0122) rides a `MidiPort`. LTC is audio: the decoder must see samples of one input channel, the generator must write samples to one output channel. Tapping a channel on the audio thread is real-time-path work with its own risk, and it needs a hardware answer (UMC1820 line-level LTC, jitter) we do not have.

## Decision
1. New module `drivers/ltc` (library `sonora_ltc`, tests labelled `drivers`). It does not depend on `drivers/surfaces`, so it does not wait for MTC's `Timecode` type; it has its own small `LtcTime` (h, m, s, frame, rate 24/25/29.97df/30; user bits ignored). Unifying the two types is a later refactor, once both are on main.
2. `LtcDecoder::feed(span<const float>)`: zero-crossing interval tracking with a self-adjusting bit clock, sync-word search (0x3FFD), emits `LtcTime` per good frame. Fixed state, no allocation after construction. A reversed sync word (tape running backwards) is reported as "not locked" in v1.
3. `LtcEncoder::render(LtcTime, span<float>)`: continues the biphase waveform across calls (phase kept), so block sizes are free. Allocation-free, so it may run on the audio thread when wired.
4. `LtcChase` / `LtcChaseDriver` (control thread): reads `LtcSampleSource` each tick and issues `api::EngineControl` locate/play/stop with the same policy as MTC: 2-frame lock window, stop after N frame periods without a good frame (a tick count, never wall clock), and **never locate while recording** (count drift instead). The policy, `LtcChase`, is pure and header-only: per tick the driver calls `observe(playhead, state)`, `on_time()` per good frame and `on_tick()` once. Lock needs two frames in step; the locate target is the start of the frame after the one decoded, plus a signed session offset.
5. `LtcGenerator` (control side): publishes the transport position to `LtcSampleSink`. Chase or generate is a constructor argument, validated at start-up and failing loudly; a rate mismatch with the session is refused. Both drivers do nothing until `start(session_rate, why)` passes `validate_ltc_config`; `why` is for the operator.
6. Time maths (`LtcTime::to_frames`/`from_frames`/`to_samples`/`from_samples`) is inline and exact in integers: 29.97 drop frame is 30000/1001 fps, labels ;00 and ;01 are skipped at second 0 of every minute not divisible by 10, the day wraps at 24 h, and `to_samples` rounds up so sample and frame round-trip.
7. Samples cross threads only through a `RingBuffer` in the later wiring item. Not here.

## Rationale
A pure codec is testable with synthetic waveforms and no device. A separate module keeps audio-tap work apart from the MIDI surface library and avoids sharing files with the MTC feature. Refusing locate while recording follows the rule that a take is never lost.

## Consequences
Two timecode types exist until unified. The audio-thread tap and the settings UI remain to do. Decoding of real, noisy, varispeed LTC is unmeasured.

## Alternatives rejected
- LTC inside `drivers/surfaces` beside MTC: wrong transport, and it would share files and CMake with MTC.
- Reuse MTC's `Timecode`: depends on an unmerged feature; stacked work is refused.
- Decode inside `Session::process()`: puts parsing on the RT path before any measurement says it is needed.
- libltc: a new dependency in the image for about 300 lines of code; revisit if our decoder proves weak.

## Unverified (hand to the researcher)
- LTC level and jitter from UMC1820 inputs and outputs; minimum usable amplitude.
- Varispeed range over which the decoder holds lock (assumption: +-10 %).
- Latency from the input tap to the control tick; default offset.
- Whether LTC out needs a hardware-clocked sample counter rather than the session's.

Amendment (tests, 2026-11-13): the hardware checks are pending, not run. None
of the following is measured yet; the tests above run only through the fakes.
- UMC1820 decode and lock: an LTC signal fed into a UMC1820 input is decoded
  to the expected frames and the chase locks on it. Pending, handed to the
  researcher.
- Generator read by an external device: the samples LTC out writes on a
  UMC1820 output are read back by an external timecode reader and agree with
  the published position. Pending, handed to the researcher.

Amendment (tap, 2026-11-14): `LtcTap` (drivers/ltc/include/sonora/ltc/ltc_tap.h) is the section 7 RingBuffer hand-off, one SPSC ring per direction; push_input/pull_output are the allocation-free audio-side calls, overruns and underruns are counted. Calling them from the engine callback and the settings UI stay with the engine wiring item; drivers never depend on engine/core.

Amendment (wiring and the Sync window, 2026-11-15; protocol 97):
1. The audio-thread half lives in `engine/sync` (`sonora_sync`, ADR-0007 §1),
   not in `engine/core`: `LtcChannelTap` copies one input channel per block
   into the `LtcTap` input ring and plays the output ring on one output
   channel, and `LtcTapCallback` runs it after `Session::process()`, as a
   `ProcessCallback` decorator the backend holds instead of the session. The
   session therefore writes every output first and the LTC channel replaces
   what the mix left there; the core and the Live Loops transport work are
   untouched. Channel choice is two atomics read once per block; nothing on
   that path allocates, locks or makes a system call (RTSan-checked test).
2. The output waits for a cushion (50 ms at the session rate) before it plays
   and again after it runs dry, so the generator's once-per-tick writes are
   not heard as a dropout per tick; the generator leads the timecode by the
   same cushion. A stale output ring is dropped while no output is chosen.
3. The control half, `LtcSyncRunner`, runs on the control server's thread
   every 10 ms while LTC is on (the server wakes at least that often), with
   a 12-tick silence budget and free-wheel shown after 6 silent ticks. It
   chases through `ServerClient`, an `api::EngineControl` attached to the
   running server, so its transport.locate / play / stop meet the same
   checks as an interface's. The rate must be the open session's timecode
   rate (24, 25, 29.97 drop, 30; 23.976 and 29.97 non-drop are refused) and
   the session's timecode origin is the offset. A session opened, or an edit
   of its timecode, restarts the driver; one that no longer fits stops the
   sync with a held notice.
4. Wire (protocol 97, renumbered from 79 then 96 after main took 88, 92, 94, 95 and 96; 78 was the audio device selection PR's): the command
   `sync.ltc.set` with "off", "chase <rate> in=<n>" or "generate <rate>
   out=<n>", and the standing `EventKind::LtcSync` (14; 12 is protocol 78's, 13 protocol 88's) carrying the
   settings, the status (off, no signal, searching, locked, free-wheel,
   generating, stopped), the last timecode and a refusal held until the next
   accepted request (`contracts/api/include/sonora/api/ltc_sync.h`). Chase
   and generate are exclusive, as §5 decided. out_1 and out_2, the monitor
   pair, are refused for generate.
5. Setup > Sync in the Qt interface: mode, rate, chase input, generate
   output, a lamp with the status and the timecode readout.
6. Review of #855: when the output starts, and when it starts again after
   running dry, anything queued past the cushion is dropped, oldest first,
   at most 4096 samples a block. After a control-thread stall longer than
   the cushion the generator writes the positions the output already passed
   in silence; played late they would leave the LTC behind the session for
   good. The tap's absent input, input overruns and output underruns while
   generating show as trouble bits in the LtcSync event, held about a
   second.
7. Varispeed: chase and generate assume the session runs at its sample
   rate. Under varispeed the generator writes one sample per playhead
   sample, so the output ring fills up (faster than 1, short writes
   counted) or runs dry (slower, a dropout and a re-prime each time), and
   the timecode goes out at the varispeed rate, not at a true frame rate. Neither is refused in v1; using LTC with
   varispeed is not supported.
Unverified, still for the researcher: everything of the 2026-11-13
amendment, plus the input-to-tick latency the chase does not compensate
(up to one tick and one period), and whether the cushion lead leaves the
generated LTC in step with the playhead at the output connector.
