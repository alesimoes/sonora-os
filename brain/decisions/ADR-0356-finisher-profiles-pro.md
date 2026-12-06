# ADR-0356: Finisher profiles: level match, true-peak ceiling, bass resolution, compressor role

- Status: Accepted (contract, slice A1); sections 4 to 7 are filled with the
  measured numbers by the slices that build them (B, C, D)
- Date: 2026-12-06
- Plan: `planning/plans/finisher.profiles_pro.md`
- Amends: ADR-0333 (Tonal Trim adaptive EQ, bands and FFT size), ADR-0345
  (editor contracts), ADR-0318 / ADR-0172 (the Master Assistant keeps the
  loudness targets)
- Protocol, session format: none. Plugin state version of Sonora Finisher
  and Sonora Finisher Track: 1 -> 2.

## Summary

An audit found that the Finisher profiles do not behave like a professional
recording chain: the output is quieter or louder than the input, the
ceiling is a sample peak that the EQ's boost can undo, one gain-reduction
meter sums two different things, the bass bands are decided on bins too
wide to see them, and the profiles are too alike. This ADR fixes the
contract the fixes share: two new parameters, `level_match` and
`ceiling_dbtp`, the split of the gain-reduction meter, the removal of the
dead `side` field of track profiles, and the state version that carries old
sessions across unchanged. The sound changes are the later slices'; this
slice changes no processing.

## Decision

1. **`level_match`** (toggle, both variants, default on). The Finisher
   compensates the chain's gain so the output keeps the input's loudness
   (BS.1770 short-term, slewed, clamped to +-6 dB; slice B2). It is not the
   existing `match`, which stays: `match` is the A/B control that moves the
   wet level to the dry one for a listening comparison; `level_match` is the
   processor's own running compensation. Appended at the end of each table:
   Master index 17 (after `quality`), Track index 11 (after `profile`). The
   two indices differ because ids are append-only and the Master's indices
   cannot move; formats address a parameter by descriptor order and id.
2. **`ceiling_dbtp`** (dB, Master only, -3..0, default -1.0). The
   true-peak ceiling, the chain's last stage (4x polyphase, BS.1770-4 Annex
   2; slice B3). The existing `guard` and `ceiling` (a sample-peak ceiling,
   -6..0, -0.3) stay until B3 replaces their use, so a saved session keeps
   its sound.
3. **State version 2, old state sounds the same.** Both descriptors move
   to `state_version` 2. `level_match` carries `absent_value` 0: a state
   written before it existed, which does not name it, loads with it off, so
   an old mix is not changed; a new instance has it on (the SDK's
   `ParamInfo::absent_value`, as the Mastering's `latency` did). No
   migration code is needed: the parameters are added, none renamed.
   `ceiling_dbtp` has no `absent_value`: until B3 nothing reads it.
4. **Meter split.** The gain-reduction meter is two: `gr_comp_db`
   (compressor) and `gr_ceiling_db` (the ceiling's limiting); slot 0
   (`gr`, fixed by ADR-0272 for the engine's history) stays and becomes
   their maximum, read-only, kept for saved sessions and the tips analyser
   for one release. **Open: the slots.** A telemetry block carries 8 meters
   (`kMaxTelemetryMeters`, `contracts/plugin/telemetry.h`) and the Finisher
   already publishes 8, so the two new meters need telemetry version 4
   (a `contracts/` change, shared memory layout, its own PR) or two of the
   existing meters must give up their slot. A1 does not take either: the
   plan said no `contracts/` change. B1 starts only after that decision.
5. **`side` of track profiles removed.** A track has one curve for both
   channels and the image is never touched, so the profile's `side` curve was
   read, clamped and never used. It is gone from `profiles_track.json`, and
   the loader accepts and ignores it in a track file (an old file or a
   user's); the master's profiles keep it, required, because the width stage
   steers to it. Per-profile `comp_role` fields arrive with B4.
6. **Loudness is not targeted here.** The Finisher preserves level and
   guards true peak; a LUFS target per profile stays in the limiter and the
   Master Assistant (ADR-0172, ADR-0318).

## Consequences

- A1 adds parameters that nothing reads yet. A new instance reports
  `level_match` on and does nothing with it until B2; the golden renders do
  not move.
- Plugin hosts that stored automation by descriptor index keep working for
  every parameter that existed: the new ones are at the end.

## 4. Level match (filled by slice B2)
## 5. True-peak ceiling and latency (filled by slice B3)
## 6. Bass resolution; the Live limit (filled by PR C)
## 7. Profile distinction, measured (filled by PR D)
