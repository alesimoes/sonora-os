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
   - Loop: by the drag's direction, not the pointer's place. Dragged out from
     any grip it adds one repeat per whole length dragged (`loop_clip`);
     dragged back it removes them only when held by the loop's end (its last
     half lap), and with none left the loop is taken away (`unloop_clip`). A
     nudge changes nothing. One undo step each.
   - Separate, pressed outside the selection: drag over a clip; on release the
     clip is cut at both ends of the range (`separate`) and the middle piece is
     selected. A range covering the whole clip is refused.
   - Separate, pressed inside the selection on that clip: the drag carries that
     range's piece along the track; the drop cuts and moves it as one Compound.
     A selection covering the whole clip just moves it. Refused in Shuffle and
     Spot, on a frozen track, and for part of a grouped or looped clip.
   - Object: a click picks a clip, Shift-click adds or removes one on any track
     (`Selection::objects`, drawn selected; a group or loop is picked whole);
     dragging a picked clip moves all by the same delta as one Compound
     (Automation Follows Edit honoured). The model has no track lock and does
     not itself refuse a move on a frozen playlist, so the gesture refuses it:
     one frozen clip in the set and none moves. Leaving the Object grabber
     drops the picks. The set stops at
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
- An Object drag is one undo step whatever the number of clips.
- Left for follow-ups: Stretch of a clip's left edge; a Trim popup entry in the
  Edit menu; a Separation range across several tracks (only the pressed clip is
  cut).

## Update 2026-12-13: Shift- or Ctrl-click picks several clips

Object mode was the only way to pick more than one clip, and the picks only
dragged along their tracks. Decided (plan `multi-clip-selection`):

- With the Grabber (Time and Object) and the Smart tool's lower half,
  Shift-click or Ctrl-click adds or removes a clip on any track; a plain click
  picks one. A click is a press released where it was: a Ctrl or Shift drag
  keeps its ADR-0375 meaning (copy, hold the time) on the clip it starts on.
  Object's Shift-drag from an unpicked clip still adds it and carries all.
  Inside a selected range both keys keep acting on the range (ADR-0368).
- The picks are `Selection::objects`, valid only while `region` is one of
  them, so any other selection replaces them. They survive a switch between
  Smart and Grab, not to another tool or Grabber mode.
- Dragging a picked clip moves all by the same time and the same number of
  visible tracks (Ctrl or Alt copies); one without a valid target refuses the
  whole drag. Clear, Cut, Copy, Paste, Duplicate and Nudge act on all, one
  Compound each. A copy of picks pastes over what lies under each clip only,
  never the gaps between. Repeat refuses several picks; every other clip
  command acts on the last one clicked.
- A Shift- or Ctrl-click in a trim, fade or select zone leaves the picks; a
  drag that left the click slop never picks.
- A move along the tracks carries each lane's automation as one edit (every
  place left cleared, then every ride laid down, from the lane as it was) and
  keeps the crossfades between picked clips. A frozen track refuses the whole
  edit (Clear, Cut, Paste, Duplicate included).
- Shuffle refuses the drag and the edits on several picks: each gap would
  ripple separately. No protocol or format change.
