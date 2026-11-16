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
3. **Idle engine tracks.** `Session::live_tracks()` is the document's track
   count, set by `PlaybackController` with every snapshot. The callback
   meters inputs only for live tracks; the other per-track work for an idle
   track is a few scalar stores (no plan nodes, no take window). An idle
   engine track cannot be armed (`may_arm_track`), so `track.arm_all` and
   `--arm-all` arm the document's tracks only.
4. **Inputs.** The backend registers `track_count` inputs. The drivers no
   longer warn that a device has fewer channels than inputs: with a
   capacity that is the normal case, and the ALSA backend already points
   inputs past the card at one shared silent buffer.
5. **Memory.** Two costs grow per engine track. The capture ring:
   `ring_seconds` x rate floats, 750 KiB at 48 kHz mono. The playback chunk
   pool (ADR-0009 §4.3) was 4 windows per track (both plans, and a second
   window for a loop take); at 128 tracks that is 6,672 chunks, 417 MiB.
   It is now both plans' windows for every track and the loop take's second
   window for 16 tracks: `(2 T + 2 min(T, 16)) x (window_chunks + 1) + 16`
   chunks. At 8 tracks this is the old figure (432 chunks, 27 MiB); at 128,
   48 kHz, 4 s window, 16 k-frame chunks, 3,760 chunks, 235 MiB. Per engine
   track that is about 1.6 MiB of pool and 0.75 MiB of ring, 2.4 MiB; 128
   tracks lock about 330 MiB. A loop take over more than 16 playing tracks
   can run the pool short; then an edit stays pending ("playback cache
   full"), and what plays is never evicted (ADR-0009 §4.3).

## Consequences
- A session or New Tracks past the capacity still refuses to play, with
  the existing notice naming the limit; raising it is a restart with
  `--max-tracks`.
- JACK shows `track_count` input ports; only the device's are connected.

## Verification
- `engine/core/tests/test_track_capacity.cpp`: 128 tracks, the last one
  records input 10 with no allocation in `process()`; idle tracks are not
  metered; the pool formula at 8 and 128 tracks.
- `engine/control/tests/test_track_capacity_document.cpp`: a new document
  has the inputs' tracks; an idle engine track refuses arm.
