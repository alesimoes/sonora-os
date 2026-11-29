# ADR-0351: track heights by drag, six presets, and command ids for step and fit

- Status: Accepted (contract and interface), 2026-11-29.
- Amends: ADR-0106 (track view: heights and hidden tracks).
- Protocol: none. The three new ids are Interface commands: the interface
  runs them and the engine is never sent them, so `kProtocolVersion` stays
  at 116.

## Summary

ADR-0106 gave a track's row one of four named heights through
`track.height <name>`. The owner asked for the Pro Tools way of sizing
tracks: drag the row's lower edge, six named heights, keys for one step
taller or smaller and for fitting the selected tracks in the window. This
ADR adds two presets (`mini`, `extreme`), a height of the row's own left by
a drag, three command ids (`track.height_up`, `track.height_down`,
`track.height_fit`), and two things a tall row does on its own (its
automation lanes, its fader and pan in the header). Heights stay what
ADR-0106 made them: how the operator looks at a session, per machine and
per session id, never in the session and never an undo step.

## Decision

1. **Presets.** `mini` 0.4, `small` 0.55, `medium` 1.0, `large` 1.7, `jumbo`
   2.8, `extreme` 4.5, as a scale of the base row
   (`ui/qt/src/track_row_geometry.h`). A row is never smaller than mini nor
   taller than extreme, however it got its height.
2. **A height of the row's own.** A drag of the row's lower edge stores a
   scale beside the preset (`TrackView::scale`, `"scale"` in
   `track-views.json`). It wins over the preset while it is set; naming a
   preset clears it. A file of an older build has no `"scale"` and reads as
   before; no version bump of that file.
3. **Commands.** `track.height` keeps its argument and now also takes
   `mini`, `extreme` and, as words, `up`, `down`, `fit`. Three ids of their
   own do the same as those words: `track.height_up`, `track.height_down`,
   `track.height_fit` (`contracts/api/include/sonora/command.h`), Interface
   domain, target Track, no argument. Without a target each acts on the
   selected tracks. Why ids and not only arguments: a key map binds a
   command; an argument a profile misspells is found when the key is
   pressed, an id it misspells refuses the whole file at load
   (`keymaps/README.md`, "Loading fails loudly").
4. **Fit.** The rows fitted share the height of the track area, within the
   limits, and the first of them is scrolled to its top.
5. **What a tall row shows.** From jumbo (`kAutoLanesScale`) a row discloses
   its automation lanes with it (`RowSpec::lanes`). The operator's own
   choice is kept apart: lanes they opened stay open when the row is made
   small again, and lanes they closed on a tall row stay closed there
   (`EditController::autolanes_closed_`). The header shows its fader and pan
   from jumbo without the track list's Header chips.
6. **What a small row shows.** At mini and small the header is one row: the
   name beside R I S M, nothing else, nothing cut.

## Consequences

- `docs/protocol/ssp/v1/coverage.json` lists the three ids as `view_only`,
  like `track.height`: an agent changes the session, not how the operator
  looks at it.
- Both shipped key maps bind the three ids and the six presets. The step
  chords are the vendors' and are marked `"verified": false` with the reason
  in the file: they were written from memory of the vendors' shortcut lists
  and not checked against them.
- Not decided here: heights in the session file (ADR-0106 says no), and a
  height per window configuration (ADR-0250's stores do not carry it).

## Tests

`contracts/api/tests/test_wire.cpp` (the ids are Interface commands),
`test_agent_tools_coverage` (every command has a coverage row),
`ui_track_views`, `ui_track_height_geometry`, `ui_track_height_presets`,
`ui_track_height_persistence`, `ui_track_height_keymap`,
`ui_edit_track_heights`.
