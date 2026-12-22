# ADR-0384: Real-time bounce takes the PDC lead

Status: Accepted (rt-engineer for the architect, 2026-12-22; plan
`planning/plans/engine.bounce_realtime_lead.md`, feature A). Amends
ADR-0302 (warm-up and gate) and ADR-0306 (dropout positions) for a plan
with delay compensation; mirrors ADR-0305 (offline `from = to - lead`).

## Summary

- §1: `RealTimeBounce::start` pins `lead = playing_report().compensation_frames`
  after the settle, gates the master tap at `start + lead` and sets the roll
  end at `end + lead`. The file's frame `i` is the timeline's `start + i`, as
  offline renders it, and its last frame is present.
- §2: A plan published during the roll with another compensation fails the
  bounce: "the delay compensation changed during the bounce; nothing was
  kept". No in-flight re-gating.
- §3: Disk dropout marks are placed at `playhead - start` (the frame where
  the silence lands), through a `lead` argument of `MasterTap::start_at`.
- §4: Nothing new on the audio thread: two control-thread stores before the
  tap is published, one more relaxed atomic load in `MasterTap::mark`.

## Context

Under PDC the plan delays every path to the slowest chain, so the master at
playhead `p` holds the timeline's `p - lead`. The real-time bounce gated the
tap at playhead `start` and stopped the roll at playhead `end`: the file
arrived `lead` frames late and missed its last `lead` frames (the worker
then failed with "the transport stopped before the end of the range"). The
offline bounce already subtracts the lead (ADR-0305).

## Decision

§1. Shift the gate and the roll end by the pinned lead, on the control
thread, before `set_master_tap()` publishes the tap. The warm-up
(`roll_from`) is unchanged: the gate is a playhead frame and moves later, so
no extra pre-roll is needed. `end + lead` is not clamped by session length:
past the last region the roll is silence plus tails, as offline.

§2. `poll()` (control thread) compares the playing report's compensation
with the pinned lead on every call; on a change it cancels the worker,
removes any file and returns the named error (not `cancelled`).

§3. A disk miss is marked at the playhead of the block that read it; its
silence reaches the master `lead` frames later. `start_at(frame, lead)`
stores the lead and `mark()` gates and offsets at `frame - lead`.

Rejected: pushing `from - lead` from `Session::process` (moves a bounce
concern into the callback, changes every tap user, and does not fix the
tail); rolling earlier with the gate at `start` (the gate compares playhead
frames, the file stays late).

## Consequences

- Real-time and offline bounces of the same range are equal sample for
  sample for a settled float mix (`test_bounce_realtime_lead`, leads 0, 37,
  255, 256, 785).
- Known gap: a disk miss read at a playhead in `[end, end + lead)` belongs
  to no file frame but is still counted as a dropout. Follow-up.
- Unproven and not addressed here: +128/+256 jitter under load (R1), silent
  or partial runs on a loaded machine (R2), the ~3 dB peak difference (R3);
  the plan's section 12 defaults apply.
