# ADR-0386: Hard clip edges are smoothed in the playback plan

Status: Proposed, 2026-12-27 (Accepted when its PR merges). Travels with the code.

## Summary
A cut inside a file steps from silence, or from other audio, in one sample, which is heard as a
click. The playback plan now smooths every such edge over 2 ms (`default_declick_frames()`,
rate / 500). The session file is never changed and nothing is shown on the timeline. Bounce,
stems, the agent's measure and Consolidate use the same rule, so a file sounds as playback did.
A split of one source stays bit for bit what the unsplit clip plays.

## Decisions
- `engine/control/src/edge_declick.*`, off the audio thread: the plan's segments get ordinary
  fades and crossfades. `Session::process()` is unchanged. Muted and missing clips are left out
  first, so their neighbours have an edge there.
- For each edge that has no fade or crossfade of the operator's:
  - two clips that continue the same channels of the same source sample to sample: untouched;
  - two clips that meet: an S-curve crossfade in the audio the right clip's file holds before the
    cut, so an attack at the cut stays whole; with less there than the left file has after the
    cut, after it instead. Its sides sum to one, so a consolidated range beside the clip it was
    cut from has no dip;
  - next to silence: an S-curve fade inside the clip, except at the start or end of an imported
    file, which is not a cut. A recorded take's ends are cuts: the take starts mid-sound.
- Never more than half a clip.
- `PlaybackConfig::declick_frames` is 0 by default and set by engine/app, so a session built by a
  test plays the document sample for sample.

## Consequences
- A bounce of an old session differs from an earlier one within 2 ms of its hard cuts.
- Each hard cut between touching clips reads two files for 2 ms.
- A gain step between two halves of a split is not smoothed; use a fade.
- Unverified by ear.

## Alternatives rejected
- Writing fades into the document: changes the operator's session and shows edits nobody made.
- A fade to zero on both sides of a touching cut: a 2 ms hole, heard on sustained material.
- Smoothing on the audio thread: it cannot know which edges continue the same source.
