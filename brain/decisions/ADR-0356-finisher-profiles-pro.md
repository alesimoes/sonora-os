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
4. **Meter split, within the 8 slots (decided 2026-12-06, architect, owner
   unavailable; recommended default taken).** A telemetry block carries 8
   meters (`kMaxTelemetryMeters`) and the Finisher publishes 8: `gr`, `in`,
   `out`, `balance`, `width`, `open`, `sat`, `trim_rms`. No telemetry
   version 4: the split needs one new slot, not two, and one existing meter
   carries no information the host lacks.
   - Slot 0 `gr` (the fixed gain-reduction slot, ADR-0272, the engine's GR
     history) becomes the **compressor's** gain reduction only (the plan's
     `gr_comp_db`). It is not kept as max(comp, ceiling): no slot is left
     for an alias, meters are live telemetry (no saved session stores
     them), and the only reader of the sum, the tips' `reduction` metric,
     is retuned by B1 against the compressor alone (plan 5.1) anyway.
   - Slot 6 `sat` gives way to **`gr_ceiling`** ("Ceiling GR", dB,
     0..12, the ceiling's limiting; the plan's `gr_ceiling_db`). Readers
     that want the total take the larger of the two.
   - `sat` was misnamed: it is the share of bands pinned at the Range
     limit, not audio saturation, and it is exactly derivable from what is
     already published (the `applied` curve and the `range` parameter).
     The host derives it: the trim panel's line and the tips' `saturation`
     input count `|applied[b]| >= range - 0.05 dB` over the 24 bands, shown
     as "at range N/24". So `TrimLayoutDecl::sat_meter` becomes optional
     (null: derive from the applied curve), a change in the plugin SDK's
     trim layout, `engine/control/src/descriptor_layout.cpp` (no longer
     required) and `ui/qt/src/trim_view.cpp`; Tonal Trim keeps publishing
     its own `sat` unchanged.
   - Kept: `in`, `out` (fixed slots), `balance`, `width` (input
     measurements, tips read them), `open` (from the air detector, not
     derivable from the curves), `trim_rms` (required by the trim layout;
     derivable too, the next to give way if a slot is ever needed).
   - The UI (B5) draws two GR bars side by side, COMP (`gr`) and CEIL
     (`gr_ceiling`), each on its own 0..12 dB scale, never summed.
   Effect: `docs/plugins/finisher.md` "Meters" lists the new set;
   `quality.json` has no meter bar and is untouched by B1 (its
   `guard_over_db` changes with B3's true-peak ceiling).
   Rejected: telemetry version 4 (16 meters): a shared-memory layout change
   for every plugin and the engine, its own contract PR, to carry a value
   the host can compute; it waits for a plugin that really has 9
   independent meters. Rejected: keeping `gr` as the max and dropping `sat`
   and `trim_rms`: both are required by the trim layout, so it costs the
   same layout change twice to keep an alias nobody needs.
5. **`side` of track profiles removed.** A track has one curve for both
   channels and the image is never touched, so the profile's `side` curve was
   read, clamped and never used. It is gone from `profiles_track.json`, and
   the loader accepts and ignores it in a track file (an old file or a
   user's); the master's profiles keep it, required, because the width stage
   steers to it. Per-profile `comp_role` fields arrive with B4.
6. **Loudness is not targeted here.** The Finisher preserves level and
   guards true peak; a LUFS target per profile stays in the limiter and the
   Master Assistant (ADR-0172, ADR-0318).

7. **Two "match" controls, two names.** `match` (A/B, existing) is shown
   as "A/B match"; `level_match` (new) as "Level match". Both descriptors
   currently say "Level match": A1 renames the display name of `match`
   before merge (the id stays, so sessions are unaffected) and B5 labels
   the switches "A/B MATCH" and "LEVEL MATCH".
8. **Modern targets (`finisher.modern_targets`, PR D).** The master
   profiles' spectral slopes move toward a measured modern corpus
   (`brain/research/modern-master-spectral-targets.md`, sections 4 and 6),
   and `tools/gen_master_profiles.py` stops treating a slope fitted on
   linear FFT bins as a log-spaced one (about 0.5 dB/oct of darkness).
   Slopes re pink, dB/oct, 1/6-octave regression: Balanced -2.66 -> -2.00,
   Rock -2.88 -> -2.40, Bright -1.83 -> -1.30, Acoustic -4.11 -> -3.90,
   Warm -3.19 -> -3.20, Electronic -1.48 -> -1.60. Only the slope moves:
   points under 100 Hz, `side`, `tonal`, `air_max_db`, `dynamics` and the
   8-16 kHz contour (the corpus is MP3) stay. Confidence medium for
   Balanced, Rock, Bright, low for the rest; the owner's lossless
   references may re-tune them later.
9. **"Profiles differ" test.** For every pair of master profiles, the
   mean-removed target shapes on the 24-band grid, over the intersection
   of their `band_hz`, differ by rms >= 0.5 dB and max >= 1.0 dB. This
   replaces the plan's 0.75 dB floor: the research gives a reason for 0.5
   (half a corpus band's standard error, about 0.3 dB/oct of slope), the
   0.75 had none, and with the new targets the closest pair sits at 0.75
   rms, so a 0.75 floor would have zero margin. It is an engineering
   threshold, not a perceptual one; no slope order is asserted.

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
