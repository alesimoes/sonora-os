# ADR-0271: The engine is sized for a track capacity, not for its inputs

Status: Accepted (2026-11-16; owner request, grade senior, coordinator-launched)

## Summary
The engine used to create one engine track per capture channel (`--tracks
auto`), or 8. A document track plays and records on the engine track at its
position, so a 35-track imported session did not play at all ("needs 35
tracks, the engine has 8"), New Tracks past 8 could not play, and channels
past the 8th of an interface picked after start were not recorded. The
engine now starts with a capacity, `--max-tracks N` (default 128, at most
1024), fixed for its life. `--tracks N|auto` only says how many tracks a new
document starts with. The backend registers one input per engine track, so
every capture channel up to the capacity can be recorded on any track. No
wire change: `Hello.track_count` already was the engine's track count, and
`Hello.input_count` now carries the channels the engine started with.

## Context
- `SessionConfig::track_count` sizes every per-track buffer when the
  session is built (CLAUDE.md: nothing allocates in `process()`). It also
  sized the backend's inputs and `engine_document()`'s tracks.
- `PlanBuilder` refuses a document with more tracks than engine tracks, so
  playback stopped for the whole session, not just the extra tracks.
- The owner's interface has 10 channels; an engine started before it was
  plugged in fell back to 8.

## Decision
1. **Capacity.** `--max-tracks` (default 128) sets `track_count`; it is never
   below `--tracks`. `SessionConfig::track_count` stays 8 by default so tests
   and offline sessions (bounce) stay small; the engine binary passes 128.
2. **Document tracks.** `SessionConfig::initial_tracks` (one per capture
   channel found at start, `--tracks N`, or 8) is what `engine_document()`
   creates and what `Hello.input_count` reports. The UI's placeholder
   document and its "N tracks" readouts use `input_count`.
3. **Idle engine tracks.** The plan carries `live_tracks`, the document's
   track count (`PlanBuilder`; the session's first plan takes
   `document_tracks()`). A plain TrackOut past it renders silence without
   reading, fading or metering, and a sum skips its edge unless the edge
   has a delay line still to play out. `Session::live_tracks()`, set with
   every snapshot, bounds the input meters; a track falling idle has its
   meter cleared. Measured with a probe calling `process()` 50,000 times
   at 64 frames, stopped, monitored inputs, on a loaded 16-core host:
   p50 6-13 us at 8 tracks, 20-45 us at 128 engine tracks of which 8 are
   live (70-90 us before the idle path), 60-90 us with all 128 live.
   What is left per idle track is the scalar per-track loops and the graph
   walk. An idle engine track cannot be armed (`may_arm_track`, `--arm N`),
   so `track.arm_all` and `--arm-all` arm the document's tracks only.
4. **Inputs.** The backend registers `track_count` inputs. The drivers no
   longer warn that a device has fewer channels than inputs: with a
   capacity that is the normal case, and the ALSA backend already points
   inputs past the card at one shared silent buffer.
5. **Memory.** Two costs grow per engine track. The capture ring:
   `ring_seconds` x rate floats, 750 KiB at 48 kHz mono. The playback chunk
   pool (ADR-0009 §4.3) was 4 windows per track (both plans, and a second
   window for a loop take); at 128 tracks that is 6,672 chunks, 417 MiB.
   It is now `reader_pool_chunks()`: three windows for every track and a
   fourth for 16, `(3 T + min(T, 16)) x (window_chunks + 1) + 16` chunks.
   Three is what the playing plan alone can need: while a loop range
   changes it holds the playhead's window and both loop starts. At 8
   tracks this is the old figure (432 chunks, 27 MiB); at 128, 48 kHz, 4 s
   window, 16 k-frame chunks, 5,216 chunks, 326 MiB. Per engine track that
   is about 2.4 MiB of pool and 0.75 MiB of ring, 3.2 MiB; 128 tracks lock
   about 420 MiB.
6. **Gates on the playing plan.** A locate and a loop change wait for the
   playing plan's windows (`DiskReader::playing_resident()`), not for both
   plans'. A pending edit that plays other audio than the playing plan on
   more tracks than the fourth window covers needs up to four windows per
   track at a locate (two per plan), more than the pool: before this, the
   locate waited until it fitted, which with no roll could be for ever.
   Now the locate lands on the playing plan, and the edit is published at
   its own gate once both plans' windows at the new playhead fit (two per
   track). A locate or loop change never plays a window that is not
   resident: the gate is the playing plan's, which is what is heard.

## Consequences
- A session or New Tracks past the capacity still refuses to play, with
  the existing notice naming the limit; raising it is a restart with
  `--max-tracks`.
- JACK shows `track_count` input ports; only the device's are connected.

## Verification
- `engine/core/tests/test_track_capacity.cpp`: 128 tracks, the last one
  records input 10 with no allocation in `process()`; idle tracks are not
  metered; the pool formula at 8 and 128 tracks.
- `engine/core/tests/test_track_capacity.cpp` also: 124 idle tracks of
  128 sound exactly as a 4-track engine does; an idle track's meter clears.
- `engine/core/tests/test_reader_capacity.cpp`: with the pool for 128
  tracks, a loop change becomes resident (three windows per track), and a
  locate with an unshared edit pending on every track lands, the edit
  resident after it.
- `engine/control/tests/test_track_capacity_document.cpp`: a new document
  has the inputs' tracks; an idle engine track refuses arm.

## Amendment 2026-12-03: the offline render's wait frees the pool

An offline bounce with inserts failed on an owner session after Sync
Tracks ("the disk is too slow to bounce this session") on an idle NVMe.
Not the pool's size: 30 stereo tracks, 1907 regions and 1353 crossfades
need at most 443 distinct chunks in any 4 s window (515 by the plan's
per-segment bound), against a pool of 2772; at most 99 source files per
window against 64 open, which the reader reopens and does not wait on.

The cause is the reuse rule (ADR-0009 §4.1): a buffer the reader unlinks
is reused only once a block has passed. The render paces itself every
half window and plays no block while it waits, so once the pool is full
every buffer unlinked during the wait stays unusable for the whole wait,
and the window never becomes resident. It worked only while the reader
thread got passes in between, while blocks ran; the cut session's slower
passes lost that race at the first full pool, 40 s in.

Decision: the offline wait (`PlaybackController::wait_window_idle()`)
tells the reader at each turn that no block runs, as after a deactivate
(`DiskReader::after_deactivate()`), so everything unlinked so far is
reusable at once. It is bounded in reader passes, not milliseconds. The
pool formula is unchanged. A wait whose last pass still found the pool
full, with every unlinked buffer reusable, is a window larger than the
pool: the bounce then names the cache and its size, not the disk. Only a
caller that runs every block itself may call it; the live engine never
does.

Verification: `engine/control/tests/test_offline_window_wait.cpp`: 30
stereo tracks cut every 600 frames with pre-aligned S-curve crossfades,
paced with no reader pass while blocks run; the old wait never makes the
window resident at the first full pool, the new one makes every window
resident with no missed chunk.
