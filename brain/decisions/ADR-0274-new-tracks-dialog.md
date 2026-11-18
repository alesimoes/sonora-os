# ADR-0274: The New Tracks dialog and confirmed multi-delete

Status: Accepted (2026-11-15; plan ui.new_tracks_dialog)

## Summary
Track > New... opens one compact dialog of rows (count, Mono or Stereo, Audio
Track or Aux Input) with an optional name prefix, and makes them all as one
undo step. `track.new` takes the rows as a text argument,
`5:mono:audio,2:stereo:audio;Drums;1` (a bare `3` stays three mono audio
tracks). Audio tracks take consecutive free capture channels. "One mono track
per input" fills the session to the audio device's capture count, offered in
the dialog and after a device is picked, never automatic. Track > Delete asks
once when the tracks hold clips and deletes a selected range as one compound.
No contract, model or wire change: everything is an existing operation
(`AddTrack`, `AddBus`, `RemoveTrack`, `Compound`, `ReorderTracks`).

## Context
The owner records drums on a UMC1820 and wants "5 mono and 2 stereo" in one
go. The old panel asked a count and made mono tracks. A USB device picked in
Preferences (ADR-0248) does not resize the session, so a session made on
onboard audio stays at 2 tracks. A Delete on a track with takes removed them
without asking.

## Decision
1. **The row spec** (`ui/qt/src/new_tracks_spec.h`), `rows;prefix;assign`:
   rows are `count[:mono|stereo[:audio|aux]]` joined by commas, count 1..255,
   the total at most 255 (the Compound holds the new objects and one reorder
   in `kMaxCompoundMembers`), `assign` is 0 or 1 (default 1). A `master` row
   is refused with "The session has one Master"; MIDI and Instrument tracks
   are not offered. A prefix may not hold `;`. A malformed spec is refused
   with the reason, nothing is made.
2. **Input rule.** Free = not used by an existing audio track (any channel).
   A mono track takes the lowest free channel; a stereo track the next free
   pair, odd-aligned (1-2, 3-4) when the device has room for it, else the first
   free pair. With assign off every track sits on the first channels, as the
   model needs one input per track channel. When the device's capture count
   is known and a track no longer fits, the track is still made (the model has
   no "no input" for an audio track) on the next channel number, and a held
   notice says how many sit on inputs the device lacks, as they would record
   silence. The dialog shows the same shortage before Create.
3. **Placement and names.** Audio tracks go below the selection (the end with
   none), in row order, the first selected. Aux Inputs are buses: `AddBus`
   appends them to the aux order, and the dialog says so. Names are "Audio N"
   and "Aux N" with the lowest free numbers; with a prefix, "Kick 1", "Kick 2",
   and a lone prefixed track is just "Kick", de-duplicated.
4. **Per-input action.** `AudioDeviceControls::captureChannels()` is the
   capture count the engine reported for the device in use (ADR-0248's
   `AudioDeviceInfo::capture_channels`, known when the device is picked: the
   list is the engine's own). The button "One mono track per input" replaces
   the rows with one row of N mono tracks, N = capture channels minus the
   inputs in use. It is hidden when the count is unknown or none is free.
   After the engine reports a different device in use (not at start-up), a
   dismissible bar offers the same; it is cleared when a session opens.
5. **Delete.** `track.delete` acts on the selected range (`Selection::tracks`)
   when asked on its first track. With any clip on the tracks' playlists it
   emits `deleteTracksRequested` and waits: "Delete N tracks and their M clips?
   Undo restores them.", Return deletes (the command again with the argument
   `confirmed`), Esc cancels. Tracks without clips go at once. A range is one
   Compound, one undo step. Non-contiguous selection is out of scope.
6. **Dialog state.** The rows are kept while the session is open and reset
   when one opens.

## Consequences
- The keymaps are unchanged: they bind the command names.
- A unit test per rule: `ui/qt/tests/test_new_tracks.cpp`.
- A UMC1820 reports 10 capture channels, 18 only with an ADAT unit present at
  power-up; the dialog uses what the engine reports.

## Amendment (owner, 2026-11-15)
The owner tried the first dialog: it offered only the Master as output, and
was cluttered. Each row now has an Output (Master by default, any aux input
the session has, or "New Aux...", one new aux input per row named "Aux N"),
set with the existing `SetOutput` in the same Compound (no contract change),
and its own Name (numbered when the count is above 1; the spec's shared
prefix remains for old callers). Row syntax: `count:width:type:output:name`,
output `master`, `new` or `b<id>`. The layout is a grid with fixed columns
under headers, `count | Mono/Stereo | type | input (auto) | output | name | -`,
the + under the last row, Create and Cancel bottom right; the Input column is
read-only and shows where the row's first track lands (`In 4`, `In 7-8`).
Rendered offscreen at 100% and 200% scale, nothing wraps or overlaps. The
Output field cycles with a click, Space or the arrows.

## Amendment (owner, 2026-11-17: "it doesn't let me select the input")
The Input column is no longer read-only. Every row opens the shared
`InputPicker` (`openFor()`): numbers only, a stereo row lists pairs
(`In 1-2`), and "Auto" goes back to the next free inputs, shown lighter and
italic. A picked row reserves its channels and the auto rows fill around them.
The spec row gains a sixth field, `auto` or `i<first>`; an old five-field row
is auto. The Output column uses the sectioned list of ADR-0265 (Output, Bus,
Main; numbers only) and an Aux Input can be routed too; its input is its own
bus, shown as `Bus N`. An invalid row (count, an input range past the
device's inputs, a device input on an aux) shows its reason inline and Create
stays disabled. Keys: Tab walks the fields, Space or Down opens the chooser,
Esc closes the chooser and then the dialog, Return creates, + and - add and
remove a row. No contract or model change.
