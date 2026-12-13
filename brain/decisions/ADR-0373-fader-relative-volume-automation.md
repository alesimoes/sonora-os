# ADR-0373: Volume automation is a dB offset on the fader

Status: Accepted (rt-engineer, 2026-12-12; plan `planning/plans/fader-relative-automation.md`,
architect sign-off 2026-12-12). Amends ADR-0027 §1, §3, §8 and §9 for volume lanes only.

## Summary

A Volume lane on a track, an aux return or the Master is an **offset in dB on the strip's
fader**, not an absolute level. The strip plays `fader dB + lane(t)`, clamped to
`kMinGainDb..kMaxGainDb`; a missing or empty lane is 0, the strip at its fader. The fader is
the base in every mode: it never follows the lane, is never frozen, and moving it moves the
whole ride by the same dB. VolumeTrim is folded into Volume. Pan, mute, send and plugin lanes
stay absolute. Old sessions migrate exactly on load. Session format **36**, api protocol
**124**.

## Context

The owner (2026-12-12): automation must be relative to the fader, "a base volume, and only
change in proportion where I changed it"; "as it is, the fader is useless". Under ADR-0027 a
Volume lane replaced the fader in Read, Touch and Latch, so the fader did nothing on an
automated track and the interface refused edits to it. A second relative lane, VolumeTrim
(ADR-0027 §8 slice 5), existed only in the Trim modes.

## Decision

1. **Semantic.** `AutomationParam::Volume` holds offsets in dB, `kMinOffsetDb..kMaxOffsetDb`
   with `kMinOffsetDb = kMinGainDb - kMaxGainDb` (-168) and `kMaxOffsetDb = kMaxGainDb -
   kMinGainDb` (+168), wide enough that every absolute lane of an older file migrates
   exactly whatever its fader. (The plan named `kMinOffsetDb = kMinGainDb`; the symmetric
   range is what makes the migration exact, so it is taken.) An offset that takes fader +
   offset to `kMinGainDb` or below is silence, and **a fader at its floor (`kMinGainDb`,
   -inf) is silence in every mode, whatever the offset** (coordinator, 2026-12-12): -inf
   plus any finite offset is still -inf.
2. **Outside the points** the lane holds its first point's offset before it and its last
   after it, as Pro Tools and Logic hold the end breakpoints; ADR-0027's evaluator is
   unchanged. An empty lane is 0. Rejected: 0 outside the points (every migrated lane would
   step at its ends).
3. **VolumeTrim is folded into Volume.** The enum value stays, decode-only. The model refuses
   a VolumeTrim `EditAutomation` and a file at 36 holding a `volume_trim` lane. The plan
   carries two lane slots (volume, pan); the engine has no trim slot and no trim atomic, and
   `ParamId::VolumeTrim` is refused (`api::kVolumeTrimRefusal`). Trim mode writes into the
   Volume lane, additively. Rejected: two relative lanes summed (two lanes to read; clearing
   one would still leave sound changed).
4. **Import Session Data** without the mix lands a track at 0 dB: the source fader is added
   to its Volume lane's offsets, so the ride keeps its level; with the mix they arrive as
   they are.
4b. **Stays absolute:** Pan, Mute, send level, send pan, plugin parameters. A relative send
   lane is a later decision if asked.
5. **Migration** (file < 36, in the reader, per track, aux return and the Master with a Volume
   or VolumeTrim lane; `common/model/src/automation_migrate_36.cpp`): `offset(t) = volume(t)
   - F + trim(t)`, F the saved static fader. Both lanes are linear in dB between their
   points, so evaluating the sum at the union of their breakpoints (both sides of a step) is
   exact; a missing volume lane contributes F, a missing trim 0. Values past the offset range
   are clamped with a point where the segment crosses the bound. **The one inexact case:** a
   track whose fader is at -inf (`kMinGainDb`) under a Volume lane it played (mode Read,
   Touch, Latch, Trim or Write/Trim) is raised to the lane's loudest point, and the offsets
   hang below it, so the lane sounds as before; switched to Off later, that track plays at
   the raised base instead of silence. Each such raise is a held load repair (`Repair` on
   `...gain_db`). **Not raised:** an aux return, the Master (the engine never played their
   lanes, ADR-0027 §9) and a track in Off or Write (they played the fader, not the lane): their
   fader stays at `kMinGainDb`, the offsets are `volume - kMinGainDb`, there is no repair, and
   the floor rule (§1) keeps them silent as they were. Saving writes 36 only.
6. **Engine** (`engine/core/src/automation_apply.cpp`): `track level = gain(base +
   offset(t))`. The base is the live fader atomic in Read (a fader moved under a lane is heard
   and ramps over one callback, as a static fader does) and the stored static in the modes
   whose ride writes (Touch, Latch, Write, Trim, Write/Trim), so the base is never moved by a
   pass. Off ignores the lane. Live (§3.7 of the plan): while the fader is held, Touch, Latch
   and Write play and write `offset_at_touch + (fader - static)`, the offset found where the
   hold began, or, for Write, the lane's offset where the pass began rolling (not the bare
   fader: a Write pass over an existing ride starts from that ride), so a touch that does not
   move writes no change; Trim and Write/Trim play `lane(t) + (fader - static)` and write the movement as
   `kWriteVolumeAdd`, which the writer adds to the old lane over the span (shape kept). A
   released Touch or Trim glides the offset back to the lane (or 0) over AutoMatch, on the
   existing return path. A fader at its floor plays silence (the lane path returns the floor,
   applied as gain 0, also for the interface's effective-level tick); where the stored static
   is at the floor in a writing mode, the held volume is neither played nor written, since a
   movement measured from -inf is no offset. The live fader and the stored static are read
   from one `mix_view()` per callback (`TrackMixView::static_gain`), so a mix published
   mid-pass never pairs one revision's fader with another's static in what the pass writes.
   No allocation, lock or throw; the trim slot's arrays are gone and a
   few per-track floats sized at construction replace them. A bounce runs the same
   `process()`, so live and bounce null (tested with callbacks cut at random sizes).
7. **Interface.** The volume lane is drawn on an offset scale: +12 dB at the top, 0 dB on a
   faint solid centre line, -24 dB above the bottom row, -inf below; a dashed base line
   labelled "base -9.0 dB" with the fader; a picked point reads "+2.3 dB (-6.7 dB)", offset
   then level. The strip's cap is the base in every mode; where a lane plays (any mode but
   Off) a tick beside the fader and the readout show the effective level. A ride always sends
   `Gain`; while rolling in a writing mode the release saves no static. The Volume Trim lane,
   the trim fader and its scenes are gone; the Automation Dip writes the Volume lane
   (`lane=trim` is kept as an alias).
8. **Numbers:** ADR-0373; session format 36 (35 is ADR-0371's; the JSON migration step 35 -> 36
   carries, the conversion happens in the reader); protocol 124 (123 is ADR-0371's). A peer of another protocol is refused at Hello, so an older
   interface never draws offsets as levels.

## Consequences

- An automated track's fader is useful again: it is the mix level, and the ride sits on it.
- Clear on the volume lane (ADR-0372) means the track at its fader.
- Copy, paste and Automation Follows Edit carry offsets: a ride pasted on another track keeps
  its shape relative to that track's fader.
- Group and VCA behaviour is unchanged: they multiply on top of base plus offset.
- Aux return and Master volume lanes are migrated and validated as offsets; the engine does
  not play them yet (ADR-0027 §9), and when it does it takes the same rule.

## Alternatives rejected

- Keep absolute lanes and make the fader a trim on top: two controls for one level, and the
  fader of an unautomated track would mean something else.
- Relative pan or send lanes: not asked; no base control the user rides against.
