# ADR-0391: A stereo track records both its inputs

Status: Accepted (rt-engineer, 2026-12-27).

## Summary

A stereo audio track captures its two inputs to one two-channel file, is heard
and metered on both, and its take lands as one stereo clip. The width belongs
to the take, not to the engine track: every engine track can record one or two
channels. The capture rings keep their size, so a stereo track has half the
headroom of a mono one. Plug-in blocks that come back late are counted in a
real-time bounce and said after a roll.

## Context

Every engine track had one channel and one input. A stereo track armed without
a word, recorded its left input to a mono file, and the closed take was then
refused by the document: the right side was lost and nothing reached the
timeline (`planning/reviews/2026-12-27-usability-mixer-recording.md`, item 1).
The document already held one input per track channel, and the input picker
already offers pairs.

## Decision

1. **Inputs.** `Track::set_inputs(left, right, width)`, and the same three in
   `PlanTrackMix` for a track that changes row. The controller fills them from
   `TrackMix::input`. As before, an armed track's inputs do not change during
   a take.
2. **Width per take.** `begin_take()` opens the file with the track's width and
   stores it as `take_width()` before the transport's Recording store. The
   audio thread takes it as a window opens and keeps it until it closes; the
   disk thread reads the width from the file's writer. A take started over
   another can differ from it in width.
3. **One ring, whole frames.** Both sides go interleaved into the track's one
   ring. A ring with less room takes the frames that fit and counts an
   overrun; never half a frame, which would swap the sides from there on.
   Boundary records keep counting samples; wrap lists hold file frames.
4. **Ring size.** Not doubled. The engine starts with 256 tracks and locks its
   memory: the rings are about 1 MiB each at 48 kHz, and doubling them would
   cost another 256 MiB on every machine. The 4 s asked for round up to 5.4 s
   mono, 2.7 s stereo, against an assumed longest disk stall of 0.5 s
   (`SessionConfig::disk_stall_seconds`, itself unmeasured: ADR-0009
   Unverified 8).
5. **A side that is not there.** With several interfaces, arming is refused
   when either side is on no connected input. With one, the missing side is
   recorded as silence so the other keeps its place, and the track does not
   show its input as connected.
6. **Late plug-in blocks.** `LatePluginWatch` adds up the plug-in client's
   `misses` while rolling. A real-time bounce counts them as plug-in dropouts,
   so its report and "stop on dropout" see them. After a roll one notice names
   the strips and their counts.

## Consequences

- No wire, session file or contract change. Old one-channel takes of stereo
  tracks stay on disk; the recovery offer still puts them in the audio pool.
- A stereo track in input monitoring is now heard in stereo; it was the left
  input on both sides.
- A bounce that used to report no dropouts can now report some: they were
  always in the file.

## Not done

- A late-block counter on each strip and in the top bar. The state block has
  the per-insert `misses` field, which nothing writes or shows yet.
- Takes of more than two channels.
