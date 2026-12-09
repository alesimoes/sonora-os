# ADR-0363: Multitrack range edits and the automation dip

Status: Accepted (contract PR, 2026-12-09: `automation.dip`, `automation.dip.repeat`, `automation_dip.h`; proposed by the architect, plan `planning/plans/ui.multitrack_range_edits.md`). `range_targets` stays in the UI (§3, plan §6): it reads the UI's `Selection`, which `common/model` cannot see.

## Summary

A time range on N tracks is one edit target. A new command `automation.dip`
lowers (or raises) the volume of every selected track by X dB between t1 and
t2, with ramp-in and ramp-out, **relative** to the automation already there,
as ONE `Compound` of `EditAutomation` members (one undo). It is computed by a
pure planner in `common/model` (`automation_dip.h`), not a new model operation:
no wire change, no protocol bump. Nudge, clip gain and fades on a multitrack
range act on every selected track and only inside the range, each as one
Compound, through the same `range_targets()` rule.

## Context

Owner, 2026-12-09: with a range over 6 guitar tracks he wants to dip their
volume by X dB at that spot, written into each track's automation at once;
moving, clip gain and fades on a multitrack selection "are not good". Read of
main (69493c181):

- `Selection` is `track` + `tracks` (a run) or `picked` (Ctrl-click), one
  `region`, and `[start, end)`. There is no multi-region selection.
- Automation range ops (`write_selection`, thin, cut/copy/paste) iterate the
  run (`lane_range_tracks`) but need an automation lane selected and shown;
  `write_selection` writes a flat absolute value, never a relative one. They
  read `span()` and ignore `picked`.
- `nudge` and the body drag move the one selected region (plus its clip
  group); a range on N tracks is not moved.
- Clip gain (`set_clip_gain`, `nudge_clip_gain`) acts on the one region.
- Fades already walk `selected_tracks()` and the range (`collect_fade_targets`).
- `Compound` (ADR-0009, max 256 members) already gives one undo step and
  one replication update for N `EditAutomation` members.
- The Volume lane is in dB, linear between points (ADR-0027), so a dB offset
  that is piecewise linear in time added to it stays exactly piecewise linear
  with breakpoints at the union of both point sets.

## Decision

1. **Planner, not operation.** `plan_automation_dip(const Snapshot&, const
   DipRequest&) -> DipPlan` in `common/model/include/sonora/model/automation_dip.h`.
   `DipRequest { std::vector<Id> tracks; Frames from, to; float db;
   Frames ramp_in, ramp_out; AutomationParam param /*Volume|VolumeTrim*/; }`.
   For each track it builds one `EditAutomation` over `[from, to]`: the
   existing points inside, plus points at from, from+ramp_in, to-ramp_out
   and to evaluated on the existing curve, each offset by envelope(t)*db
   (0 at the ends, 1 on the plateau, linear on the ramps). Points outside
   are untouched. A track without the lane is seeded from its fader
   (`TrackMix::gain_db`; 0 dB for VolumeTrim). Values clamp to the lane's
   range and the plan reports `clamped` tracks. Ramps longer than the range
   shrink in proportion. Members exceed `kMaxCompoundMembers` or a point
   past `kMaxAutomationPoints`: the plan is refused, never truncated.
2. **Command.** `automation.dip` (CommandTarget::None, Interface domain)
   opens the Dip dialog; with an argument `db=..;in=..;out=..;lane=volume|trim`
   it applies without the dialog (keymaps, scripting). `automation.dip.repeat`
   applies the last values. Interface-domain commands do not change the wire
   (as ADR-0085): **no protocol bump**; protocol 122 is not consumed.
3. **Targets.** One function `range_targets(const Selection&)` (run or
   picked, ascending, MIDI tracks kept for automation, skipped for audio
   edits with a notice) replaces the ad-hoc `span()` loops for the range
   edits in this ADR. Automation lanes need not be shown or selected.
4. **Range nudge and drag.** With a range on N tracks and no single region
   selected, nudge and a body drag inside the range move every region that
   starts inside the range on every target track by the same delta, and the
   range with them, as one Compound of `MoveRegion` (clip groups expanded,
   automation moved when Automation Follows Edit is on). Regions that only
   overlap the range edge are split at the edge first (Pro Tools' Edit
   selection nudge on a partial clip behaves the same: unverified, the
   researcher checks it; default stands until then).
5. **Range clip gain.** On a range: a region wholly inside takes `gain_db`;
   a region cut by the range gets clip-gain line points (with the dip's
   ramps) only inside the range. One Compound of `SetRegionGain`.
6. **Fades and cut/paste** keep their behaviour, read targets through
   `range_targets` (so `picked` works too).

## Rationale

- A new `TrimAutomation` operation would need a protocol bump, an op codec
  entry, a family slot in the `Operation` variant (the known compile-time
  trap) and engine replay code, for something `EditAutomation` already
  expresses exactly. The planner is pure, unit-testable without Qt and
  reused by the UI, the TUI and the agent.
- Relative in dB keeps every move the owner already wrote, which is what a
  dip on 6 automated guitars must do; an absolute write (as
  `write_selection`) would flatten it.
- One Compound = one undo, one replication update, atomic refusal.
- Nothing touches the RT path: the engine plays the lanes it already plays.

## Consequences

- Cost later: the planner owns the curve-evaluation rule; if ADR-0027 ever
  adds curved segments the planner must follow (its test pins linear).
- A dip on a lane in Off mode is inaudible; the dialog says so per track and
  does not change the mode (default; changing modes silently is worse).
- 256-member cap: a range nudge over many regions can be refused; the
  message names the cap. Measured cost of 256 members is in ADR-0009.
- `range_targets` becomes the one rule; later range edits must use it.

## Alternatives rejected

- **New model operation `DipAutomation` on the wire (protocol 122).**
  Rejected: duplicates `EditAutomation`, costs a protocol bump, codec,
  variant growth and engine work, with no behaviour the Compound lacks.
- **Write to the VolumeTrim lane only (Pro Tools' trim).** Rejected as the
  default: trim is heard only in non-Off modes and is hidden to most users;
  kept as the dialog's `lane=trim` option.
- **Apply through an edit/mix group's relative gain.** Rejected: a group
  changes the fader, not the automation over a time range.
- **Absolute target level (write X dB flat).** Exists already as
  `automation.write_selection`; it flattens existing moves.

## Unverified

- Pro Tools' behaviour for nudging an Edit selection that cuts a clip
  (split vs. whole clip): researcher, from the Pro Tools Reference Guide.
- Default shortcut `Ctrl+Alt+D` is free in `protools.json` and `logic.json`:
  checked by the keymap conflict test in slice D.
