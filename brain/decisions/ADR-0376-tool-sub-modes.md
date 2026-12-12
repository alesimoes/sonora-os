# ADR-0376: Trim and Grabber sub-modes

Status: Accepted (ui-engineer, 2026-12-12; plan `planning/plans/editing-copy-move-trim.md`, PR B).
Companion of ADR-0375 (PR A, region moves to another track); this one is its own
ADR because the two PRs merge separately.

## Summary

The Trim and Grabber tools get the sub-modes an engineer expects from them:
Trim is Standard, Stretch (Pro Tools' TCE trim) or Loop; the Grabber is Time,
Separate or Object. The mode is interface state like the edit mode (no
undo step, no wire), shown on the toolbar button, stepped by pressing the
tool's key again, chosen from a list on the button, and kept in the
preferences file. Seven Interface-domain catalog ids; no protocol bump, no
model operation, no session format change.

## Context

The owner reported that the three Trim options of the tool "do not work". There
was nothing to work: the tools had no sub-mode state anywhere, so Trim was
Standard only and the Grabber Time only. Stretch and Loop existed as parts
(`elastic ratio`, ADR-0175; `loop_clip`, ADR-0098) with no drag to reach them.

## Decision

1. State: `TrimMode { Standard, Tce, Loop }` and `GrabMode { Time, Separation,
   Object }` in `ui/qt/src/tool_modes.h`, held by `EditController`. The
   operator's words are Standard, Stretch, Loop and Time, Separate, Object (own
   names; the ids keep `tce` and `separation`).
2. Commands: `tool.trim.standard|tce|loop`, `tool.grab.time|separation|object`
   (each also picks its tool) and `tool.mode.next` (steps the current tool's
   mode; a tool without modes refuses, held). Catalog entries in the
   Interface domain, SSP coverage rows `view_only`.
3. Repeat press: the key router gives `tool.trim` and `tool.grab` the argument
   `key` when a key (not a click) sent them; the handler steps the mode when
   its tool is already current. So F6 F6 F6 and ctrl+2 cycle, and a click on
   the button never does. A rule in the dispatcher, not a second chord.
   `logic.json` gets nothing: Logic has no equivalent.
4. Gestures (`edit_tool_modes.cpp`; the ordinary press, move and release hand a
   moded drag over through `Drag::Mode`):
   - Stretch: drag a clip's right half; the preview is the new length; the drop
     sends `audio.elastic ratio=R` for that clip through the one path the Warp
     panel uses (`elastic_command`). A ratio outside 0.25..4 (`api/elastic.h`,
     the limits `ui/tce`'s `TceDialog` applies) is refused with a held notice;
     so is the left half, no engine link and an engine without the stretcher.
     `ui/tce` sits above `ui/edit` in the module graph, so the controller
     applies the same limits itself and does not link it.
   - Loop: drag a clip's end past itself; the repeats are counted from the end
     of the loop's first clip (`loop_clip`, one Compound); dragged back inside
     it, the loop is taken away (`unloop_clip`). One undo step each.
   - Separate: drag over a clip; on release the clip is cut at both ends of the
     range (`separate`, one Compound) and the middle piece is selected, ready for
     the Time grabber. A range covering the whole clip is refused.
   - Object: a click picks a clip, Shift-click adds or removes one on any track
     (`Selection::objects`, drawn selected); dragging a picked clip moves all by
     the same delta as one Compound (Automation Follows Edit honoured, a clip the
     model refuses, a locked track, refuses the whole gesture). The set stops at
     the session start. Refused in Shuffle (each track would ripple by its own
     amount) and Spot (it asks one clip at a time), held.
5. Persistence: the sub-modes go in the preferences file (`trim_mode`,
   `grab_mode`), as the edit mode does; the plan's "UI-state block that stores
   the tool" does not exist (the tool itself is not stored). Preferences version
   5 -> 6; a file without the keys, versions 1 to 5, opens on Standard and Time;
   an unknown name is refused loudly like any other.
6. Toolbar: `ToolIconButton` takes `choices` (word, command, short mark); a
   right-click or press and hold opens the list under the button, the current
   word in the accent colour; the button shows the mark ("Str", "Lp", "Sep",
   "Obj") and its tooltip names the mode. A plain click only picks the tool.

## Consequences

- Stretch is as good as the engine's render: the drag shows the new length, not
  the stretched waveform.
- Object previews only the picked clips' new places; an Object drag is one
  undo step whatever the number of clips.
- Left for follow-ups: Separate does not move the cut-out piece with the drag
  (it selects it); Stretch of a clip's left edge; a Trim popup entry in the
  Edit menu.
