# ADR-0298: Meter channel layout in plug-in meter info

- Status: Accepted (contract). The engine slice (descriptor hint
  `"channel"` in `engine/control`) and the interface slices (U1..U4,
  `LevelMeter.qml`) amend the Status when they land.
- Date: 2026-11-20
- Plan: `planning/plans/ui.meter_notation.md` (slice C1)
- Builds on: ADR-0057 (meters in the catalog, telemetry), ADR-0012
  (plug-in catalog). Protocol 108 (the plan reserved 103; 103..107 were
  taken by other branches, the coordinator assigned 108).

## Summary

- Every level meter in the app is to read the same and say which channel
  it shows ("M", "L", "R"). Track, aux and master meters already carry
  their channel count; plug-in meters did not: `PluginMeterInfo` had no way
  to say that "in" is mono, left or right.
- `PluginMeterInfo` gains `channel`, a `MeterChannel`
  (`contracts/api/include/sonora/api/meter_channel.h`): Unspecified (0),
  Mono, Left, Right. Append-only; wider layouts may come later.
- A Left and a Right of the same `PluginMeterKind` are one stereo meter,
  drawn together, left first.
- One rule set, `meter_channel_problem()`: the wire decoder refuses a
  channel past `kLastMeterChannel` ("has a channel this version does not
  define") and, for a kind, a count of Left unequal to its count of Right
  ("has a left meter without its right" / "a right meter without its
  left"). The descriptor parser applies the same rule to the native hint.
- Wire: the PluginCatalog entry writes `channel` after each meter's `max`;
  protocol 107 -> 108; Hello refuses other versions, so a new interface
  never decodes an old entry.
- Fallback for Unspecified (every third-party plug-in, every hint without
  `channel`): the interface counts the dB level meters of one kind: one =
  "M"; two = "L", "R" in slot order; three or more = named rows, no guessed
  labels.
- Fake: `fake_meter_channel_plugin()` (stereo input L/R, mono output, GR),
  outside `fake_catalog()` so the catalogs interfaces were tested against
  stay as they were (the ADR-0308 precedent).

## Context

The owner could not read a plug-in's meter (2026-11-19). PR #1040 gave the
plug-in panel titles and axis names; the plan's remaining parts are one
notation for every meter and channel labels. The interface cannot label a
plug-in meter without the plug-in saying which channel it measures, and
guessing from names ("In L") is fragile.

## Decision

As in the Summary. The descriptor hint: `apply_descriptor_hints` accepts an
optional `"channel"` of `"mono" | "left" | "right"` per meter; absent is
Unspecified; any other value refuses the hints, as an unknown `kind` does.
Native plug-ins declaring channels is a plugins-track follow-up.

## Consequences

- Protocol bump: every version assertion moves 107 -> 108.
- No state layout, session, window or telemetry format change
  (`kTelemetryVersion` stays 2); no RT path change.
- The engine half (descriptor hint) and the interface half are separate
  slices of the same plan.
