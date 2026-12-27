# ADR-0287: Overlapping groups - a track in more than one group

- Status: Accepted (owner decision 2026-11-17; plan `ui.groups.manage`)
- Date: 2026-11-17
- Amends: ADR-0041 §2 (a track in at most one group), §3 (how a move is
  expanded), §4 (arm)
- Progress item: `ui.groups.manage` (contract slice C)

## Summary

- A track may be a member of any number of groups, as in Pro Tools (a
  "Drums" and a "Kick+Snare" group sharing tracks). `SetGroup` no longer
  refuses a member that is in another group.
- A move of attribute `a` on the leader reaches the members of every active
  group that holds the leader and carries `a`, **one hop**, each peer once,
  in session track order.
- Volume: Relative adds the leader's dB change **once**; if any linking
  group holding the peer is Absolute, the peer takes the leader's value
  (**Absolute wins**). Mute, Solo: copied. Arm: the union, skipping a peer
  that may not record.
- Still **one Compound** of `SetMix` per move; nothing new on the audio
  thread.
- Session format 31 (the plan reserved 26; main was already at 30), protocol
  99. Window format unchanged.

## Context

ADR-0041 §2 kept a track in at most one group, so `linking_group()` could
return one group and every caller expanded a move through it. The owner asked
for Pro Tools' overlap on 2026-11-17. Without a rule, a shared track would be
moved once per group (double delta), or by whichever group came first (an
order the operator cannot see).

## Decision

Definitions: for a move of attribute `a` on track `L` (the leader, the track
under the hand), the *linking groups* are the active groups that contain `L`
and carry `a`; the *peers* are the union of their members minus `L`,
deduplicated, in session track order.

1. **One hop, no transitivity.** Only groups that contain the leader apply.
   A peer's other groups do not chain: Kick in Drums and in Kick+Bass, moving
   Snare (Drums only) moves Kick but not Bass. No feedback loop is possible,
   the reach of a move is visible in the leader's group tags, and the
   expansion is O(members of the leader's groups) with no fixpoint loop.
2. **Each track gets exactly one value.** The leader keeps its own; a peer
   reached through several groups gets one value, computed once:
   - Volume, every linking group holding the peer Relative: the leader's dB
     change added once, clamped.
   - Volume, any linking group holding the peer Absolute: the leader's new
     value. Absolute is the stronger statement and makes the result
     independent of group order.
   - Mute, Solo: the leader's new state (a union; idempotent).
   - Arm: the engine arms the union of peers with the leader's state,
     skipping a peer that may not record (ADR-0041 §4 otherwise unchanged).
   - Selection, Edit: the union of the linking groups' members, one hop.
     Edit is honoured by the interface since 2026-12-27
     (`ui.groups.edit_link`): a time selection on a member covers the audio
     members, a selected clip selects the members' clips with the same start
     and end, and each edit is one Compound of existing operations. A member
     with no such clip is left alone and named in a held notice; a frozen
     member refuses the whole edit. Nothing on the wire or in the file
     changed.
3. **Deterministic.** Peers are ordered by session position and the
   per-peer rule is order-free, so two replicas expanding one move build
   byte-identical Compounds.
4. **Still one Compound, audio thread untouched.** `group_follow()` returns
   at most one `TrackMix` per peer; the dedup is inside the model function,
   never in callers. The interface sends leader and followers as one
   `Compound` of `SetMix`, one revision. A fader ride sends one
   `ParameterChange` per peer per step with the peer's mode resolved once at
   the start of the ride. The audio thread reads only its per-track atomics.
5. **Model rules.** `SetGroup` still refuses fewer than two members, a
   member that is not a track, a member listed twice in one group, no
   attribute, a name that is not UTF-8, more than `kMaxGroups` (64) groups.
   Deleting a track removes it from every group; a group left with fewer
   than two members is dropped in the same step; undo restores all.
6. **Versions.** Session format 31: the writer is unchanged, so a file
   without overlap differs from its version 30 save only in the version.
   The v30 -> v31 migration refuses a file at 30 or lower that names a track
   in two groups (no such reader accepted it). A build that reads up to 30
   refuses a version 31 file whole by its version gate rather than load
   groups it would mis-apply. Protocol 99: a 98 peer would refuse an
   overlapping `SetGroup` mid-session, or expand a move through one group
   only, so Hello refuses the mismatch at connect time.

## API (`common/model` `groups.h`)

- `linking_group()` is replaced by `linking_groups(e, track, attr)`: the
  ids of the linking groups, in `e.groups` order.
- `group_peers(e, track, attr)`: same signature, union semantics.
- `peer_volume_mode(e, leader, peer)`: `VolumeMode::Relative` or
  `VolumeMode::Absolute` per rule 2.
- `group_follow_gain(VolumeMode, peer_db, from_db, to_db)` takes the mode
  instead of a `Group&`.
- `engine/control` `group_arm.h`: `arm_peer_tracks(e, engine_track)`, the
  engine's arm expansion, moved out of the control server so it is tested.

## Rationale and alternatives

A transitive closure needs a cycle guard and makes the reach of a fader
unpredictable during a take. "First group wins" or "lowest id wins" makes
volume depend on creation order, which the operator cannot see. Summing
deltas per group double-moves a shared track. The chosen rules are a pure
function of (snapshot, leader move), testable without the engine.

Rejected: (a) one group per track with "linked groups" on top - not what
the owner asked, extra UI; (b) transitive closure - loops, surprise reach;
(c) storing the group effect per track - violates ADR-0041 §3 and grows the
session.

## Tests

`common/model/tests/test_groups_overlap.cpp` (rules 1-5),
`common/model/tests/test_groups_overlap_file.cpp` and the fixture
`v30-groups.sonora` (rule 6, file), `engine/control/tests/test_group_arm_overlap.cpp`
(arm union), `contracts/api/tests/test_wire.cpp` (98 refused against 99).
