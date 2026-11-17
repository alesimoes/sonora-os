# ADR-0260: Auditioning a loop through the engine (protocol 88)

Status: Accepted (2026-11-15; architect, plan `planning/plans/logic.loop_browser.md` section 3)

## Summary
The Loops panel (ADR-0163) auditions a loop by asking the engine, which plays
it on one preview voice. Protocol 88 adds the commands `loop.preview.start`
(argument: gain in thousandths, tempo ratio in millionths, absolute path) and
`loop.preview.stop`, the event `EventKind::LoopPreviewEnded` (13, flags a
`LoopPreviewEnd`, text the file) and the capability `loop.preview`; the
commands are installed only beside the capability. The engine decodes and
stretches the file on its disk thread before the voice starts; the audio
thread only reads a preallocated 60 s stereo buffer. A start is refused, in
the reply, while a take records, for a file that does not decode, and for one
longer than 60 s once stretched. Contract: `contracts/api/include/sonora/api/loop_preview.h`.

## Context
ADR-0163 put the loop browser's audition behind `ILoopAudition`, with only a
fake behind it. The interface and the engine are separate processes
(ADR-0007), and the engine owns the audio device, so a preview the operator
hears has to be the engine's. Inserting a loop needs no new wire: it is an
import (`audio_importer`) and the existing region operations.

## Decision
1. **Wire.** `loop.preview.start`, target none, argument
   `encode_loop_preview_argument()`: `gain_milli TAB ratio_micro TAB path`.
   Integers, not decimals, so no locale's decimal point misreads them; the
   path last and absolute, with no control byte, so it cannot shift a field.
   Gain 0..4000 (4x), ratio 250000..4000000 (a quarter to four times the
   loop's tempo). `loop.preview.stop` takes nothing and is Ok with nothing
   playing. A start while one plays replaces it.
2. **End event.** `LoopPreviewEnded` is sent once per preview when it stops
   sounding, with why: Finished, Stopped, Replaced, Recording (a take
   started), Closed (the session closed or another opened). It does not
   stand; a client attaching later is sent none. The decoder refuses a
   reason this version does not define and an event with no file.
3. **Refusals are the reply's**, worded once in the contract
   (`loop_preview_recording_refusal()`, `loop_preview_too_long_refusal()`,
   `loop_preview_undecodable_refusal()`) so the engine, the fake and the
   panel's held notice say the same thing. Never a silent no-op.
4. **Real-time rules.** One voice. The control thread hands the disk thread
   the job; the disk thread decodes and stretches offline (the
   `time.elastic` renderer) into a buffer preallocated at session
   construction, sized `kLoopPreviewMaxSeconds` (60) of stereo at the session
   rate, and publishes it to the audio thread through an atomic slot. The
   audio thread reads that buffer with its own cursor and sums it into the
   monitor bus after the session mix: no allocation, lock or file I/O, and
   never into a recording path. The end is queued through the existing
   engine-event ring.
5. **Never under a take.** A start while a take records or is starting is
   refused; a take that starts ends the preview (Recording) in the same
   period. A take must not be disturbed.
6. **Fake.** `FakeEngine` with `kCapabilityLoopPreview` in its capabilities
   runs both commands by these rules, with test-given files
   (`add_loop_file(path, seconds)`) and `finish_loop_preview()`; without the
   capability they answer NotImplemented, as an older engine does.

## Consequences
- A peer of another protocol version is refused at Hello.
- The engine slice installs the two commands and announces the capability
  together, and adds them to `FakeEngine::engine_commands()` only if it
  installs them unconditionally (engine/control's `test_control` compares).
- A loop longer than 60 s at the session tempo cannot be auditioned; it can
  still be inserted.

## Alternatives rejected
- **Playing the preview in the interface process** (Qt Multimedia): a second
  client of the audio device, outside the engine's routing, and sound the
  engine cannot stop when a take starts.
- **Streaming the file from disk on the audio thread**: file I/O on the RT
  path; the 60 s bound makes a whole-buffer preload cheap.
- **Decimal gain and ratio on the wire**: `strtod` reads the locale's decimal
  point (the trap `elastic.h` and `varispeed.h` already avoid by hand).

## Amendment 2026-11-15: the engine slice (rt-engineer)
Following the research note `brain/research/2026-11-15-loop-browser.md` §1
(Rubber Band's offline render costs 3 to 19 s a minute here; Varispeed
about 0.1 s):
- **Tempo.** Within 0.5% of the loop's tempo the file plays unstretched;
  otherwise it plays Varispeed (resampled; the pitch follows the tempo).
  The interface knows the ratio it asked for, so it says "pitch follows the
  tempo" itself; the reply carries no text on Ok. A Rhythmic render on a
  worker, cached by file hash and ratio, is a follow-up.
- **Where it decodes.** Varispeed is cheap enough to run in the start's
  handler on the control thread, so the refusals stay in the reply. The
  audio thread still only reads a preallocated buffer.
- **Two slots.** `LoopPreviewVoice` (engine/core) holds two stereo slots of
  `kLoopPreviewMaxSeconds` each (about 46 MB at 48 kHz), so a new preview
  loads into one while the other sounds and nobody waits; a third start
  while one sounds and one is queued is refused ("still starting").
  Built by engine/control only when `Options::loop_preview_seconds` is set
  (engine/app sets 60), which is also when the commands and the capability
  exist; `FakeEngine::engine_commands()` is unchanged.
- **Ramps.** 64 frames in on a start, out on a stop, a replace or a take,
  so none clicks. A take ends the preview in the period it starts,
  count-off included.
