# ADR-0273: Direct hardware outputs (session format 30, protocol 93)

Status: Accepted (architect, 2026-11-15; plan `planning/plans/routing.direct_hardware_outputs.md`).
Amends: ADR-0060 (hardware output paths), ADR-0024 section 5.
Backlog: `routing.direct_hardware_outputs`.

## Summary

Any strip, a track with audio or an aux bus, can play on any output the device has, mono or stereo, picked in one undo step. The bus-as-path model of ADR-0060 stays: `Bus` gains `hardware_width` (1 or 2) and `implicit`, `hardware` may be any channel, and paths may overlap each other and the Master's pair, because the engine adds them. A new operation, `RouteToHardware {strip, first, width}`, finds the path on those channels or makes an implicit one ("Out 8", "Out 15-16"), routes the strip there, and removes implicit paths nothing uses. `SetBusPath` gains `width` and makes a path explicit. Hello carries `output_names`, and the AudioDevices report carries them again when the device changes. Session format 30, window format 25, protocol 93.

## Context

The owner (2026-11-15, a 12-output interface, 20 with ADAT) needs a track on output 8, 16 or 20, and an aux bus on any output too. ADR-0060 needed a bus made first in I/O Setup, an even stereo pair, and no two paths on one pair. That is three steps and a visible half-state for one routing choice, and it refuses setups that are normal on a console: a mono wedge, a pair starting on an odd output, a cue that also plays on the main outputs.

## Decision

1. Model. `Bus::hardware_width` is 1 or 2 (default 2), meaningful only on a path; a path is valid when `hardware + hardware_width <= kMaxOutputChannels`. `Bus::implicit` is true only on a path made by `RouteToHardware`; the Mix window's aux strips and I/O Setup hide it. The overlap refusals of ADR-0060 (another path, the Master's pair) go, from `SetBusPath` and from the session check. `SetMonitorBus` still keeps the Master off an explicit path's channels; an implicit path never holds it off.
2. `SetBusPath {bus, name, first, width = 2}`. It clears `implicit`, so naming a path in I/O Setup keeps it. Refused: unknown bus, bad name, width not 1 or 2, channels past 64.
3. `RouteToHardware {strip, first, width}` in its own header, `routing_ops.h`, one more entry in the `MixOp` family. `first == kNoHardwareOut` routes to the Master. Otherwise it uses an explicit path on (first, width), else an implicit one, else makes an implicit one with the session's next id, then applies `SetOutput`. Refused when the strip is a path, a MIDI track or unknown, for a bad width or range, and when a new bus would pass `kMaxBuses`.
4. Cleanup. After `SetOutput`, `RemoveTrack` and `RemoveBus`, and so after `RouteToHardware`, in the same undo step, an implicit path with no strip routed to it, no send or key into it, no sends, automation or inserts of its own, and a default fader, pan, mute and solo is removed.
5. Session format 30: a path may carry `"hardware_width": 1` (left out when 2) and `"implicit": true`, and its `hardware` may be odd. A file of 29 or lower opens as before; one holding either key or an odd start is refused.
6. Protocol 93 (reserved as 91; renumbered when 92, ADR-0270, landed first): the operation codec carries `width` on `SetBusPath` (required) and `RouteToHardware`; the undo window's aux bus carries `hardware_width` and `implicit` (window format 25). `Hello::output_names` has `output_count` entries, the backend's port names or empty ("Out N" in the interface); a count mismatch is refused at decode. The AudioDevices event's state line carries the running device's output names after its six fields. A peer of another version is refused at Hello.
7. Engine (slice S2): a `PathOut` adds into the outputs instead of copying, mono as (L+R) x 0.7071; channels past `output_count` are skipped, so a route the device lacks plays nowhere and is never refused at load.

## Rationale

A hardware output is already a bus with a destination; making one on demand keeps one routing model for every strip kind, so loops, solo, PDC and undo need nothing new, and the strip's `output` still names a bus. Summing instead of refusing overlaps matches a console and removes a refusal the user cannot act on from the chooser.

## Consequences

- An aux bus picks a hardware output exactly as a track does, through the same chooser.
- Implicit buses count toward `kMaxBuses`; reaching it is a loud refusal.
- The UI must hide implicit buses and show a route past the device as missing (plan section 6).
- The engine's port names are not yet passed into `ControlOptions::output_names`; until the driver work does, Hello sends empty names and the interface shows "Out N".

## Alternatives rejected

(a) A `hardware` field on Track and on Bus beside `output`: every strip kind, the plan (a strip-to-device edge), PDC, solo, loops and the chooser would each get a second case; ADR-0060 rejected it for the same reason.
(b) Separate OutputPath objects with their own ids: new ids, operations and chooser entries for what a bus with a destination already is.
(c) A channel encoded in `output` as a reserved id range: it hides width and validity in an id and breaks the "an id names a bus" invariant that undo, loops and the Mix window rely on.
(d) AddBus + SetBusPath + SetOutput from the interface: three undo steps and a visible half-state.

## Amendment (2026-11-16): a path on Main's outputs goes through Main

Owner bug: a track on Out 1 or Out 2 while Main plays Out 1-2 bypassed Main's
inserts, sends and fader. Pro Tools treats a mono sub-path of the Master's
output path as part of it, so the engine now does too. The plan builder hands
Main's outputs to the layout (`MixLayout::main_out`); a path whose channels
lie inside them is laid out as an ordinary bus into the BusSum, not a PathOut:

- a stereo path on exactly Main's pair (Out 1-2 with Main on 1-2) is Main;
- a mono path on Main's left or right folds its return after its fader,
  (L + R) x 0.7071 as a mono PathOut does, onto that side alone, the other
  side silent (`PlanNode::main_side`). A centred mono track at the -3 dB law
  arrives at unity on that side: no pan-law surprise, same level as before;
- any other path (Out 3, Out 2-3 straddling Main, a pair swapped against
  Main's) stays a direct PathOut, aligned with the Master as before.

No session format or wire change: the routing is derived from the existing
path and Main outputs at plan build, and follows a change of Main's outputs.
