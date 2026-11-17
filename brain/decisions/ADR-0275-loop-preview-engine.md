# ADR-0275: The loop preview voice in the engine

Status: Accepted (2026-11-16; rt-engineer, plan `planning/plans/logic.loop_browser.md` section 4)

## Summary
ADR-0260's engine side lives in its own module, `engine/loop_preview`,
compiled into `sonora_control` as `engine/elastic` is and exposed through one
`install_loop_preview()`. The voice owns two stereo slots of 60 s at the
session rate, allocated when the session is built, and a single atomic
mailbox word; a replacing start never waits on the audio thread. A worker
thread decodes, converts the rate and, outside half a percent of unity,
stretches only the loop's own length (Rhythmic; Varispeed past 30 s),
cached by (decoded content hash, ratio). Ends travel back through a
`RingBuffer` the control thread drains into `LoopPreviewEnded` events.

## Context
ADR-0260 fixed the wire, the refusals and the real-time rules but not how
the buffer is handed over, how a replace avoids a wait, or where the code
lives while `engine/core`, `engine/control` and the root `CMakeLists.txt`
are held by other features.

## Decision
1. **Module.** `engine/loop_preview` (headers `sonora/loop_preview/`):
   `PreviewVoice` (the audio thread's), `PreviewRenderer` (the worker's),
   `LoopPreviewService` and `install_loop_preview(registry, out, deps)`.
   Deps are injected: the session rate, `recording()`, the elastic
   `StretcherFactory` (empty: a linear resampler, so a build without the
   library still auditions) and `announce(EngineEvent)`. The server's
   one-line call, the root `add_subdirectory` (after `engine/elastic`) and
   the call of `voice().process(monitor_l, monitor_r, n, take_active)` after
   the session mix are the follow-up `logic.loop_browser.wire`.
2. **Two slots, one word.** The mailbox holds a start (slot, id) or an end
   (Stopped, Closed); the audio thread exchanges it to zero at the top of
   process(). The producer, under the service's lock, withdraws an untaken
   start by exchanging the word itself: if it gets a start back, that start
   never sounded and ends from the control side; otherwise the audio thread
   has taken the last start posted, and the producer writes the other slot.
   One slot would need the audio thread to acknowledge a release, which a
   stopped device never does. The cost is 2 x 60 s of stereo float (46 MB
   at 48 kHz), allocated and touched at construction.
3. **Refusals before the worker.** The handler parses, refuses while
   `recording()`, then probes the header: a file that does not decode, or
   one longer than 60 s at the session rate once played at the ratio, is
   refused with the contract's wording. A file that passed the probe and
   then fails to decode ends Finished, having played nothing.
4. **Stretch.** A ratio within 5000 millionths of unity plays the loop as
   it is. Otherwise one warp marker at the loop's last frame stretches its
   own length; loops longer than 30 s use Varispeed so the worker is not
   held for seconds. The two most recent results are cached.
5. **Ends.** The audio thread ends a preview Finished, Replaced, Stopped,
   Closed or Recording (a take open or starting in this period, passed by
   the caller), writing `{id, why}` to a 16-slot ring; a full ring is
   counted (`end_overruns()`), never waited on. The control thread's
   `follow()` maps ids to paths and announces each end once.

## Consequences
- Nothing in `PreviewVoice::process()` allocates, locks or does I/O; it is
  `SONORA_RT`, so the RTSan build checks it.
- The module builds and its tests run only once the wire follow-up adds the
  root `add_subdirectory`.
- `close()` ends a playing preview through the audio thread; with the
  device already stopped its Closed event waits for the next callback.
