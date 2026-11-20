# ADR-0297: Mix and Edit share track visibility; groups list and group colour in Mix

Status: Accepted (2026-11-19; plan planning/plans/ui.mix_edit_sync.md)

No protocol, session format or contract change: all of it is interface state.

## Summary
`TrackViewModel` (ADR-0106) is the one place that says a track is hidden. The
Edit rows read it and so do the Mix strips; Hide, Show Only, Show All, a
group's eye and a multi-selection act on both windows because there is only
one state. The Mix window keeps for itself only what the Edit window has no
row for. The Groups list is also in the Mix window, and a track in a group
wears the group's colour as a 4 px bar on its name plate in both windows.

## Decision
- `MixWindow.qml` reads `trackViews.rows[i].hidden` for the strip of track
  `i`; `setStripHidden("t<i>", ...)` forwards to `setHiddenHeld`, so a refusal
  (an armed track is never hidden) is the held notice of the view model. The
  `GroupsList.membersHidden` relay in `Main.qml` is deleted.
- Mix-only state, kept in the window: the hidden buses and VCAs (`"a0"`,
  `"v1"`; the Master is pinned), scroll, strip width, section views. Edit
  keeps scroll, zoom and track heights. None is written to the session file.
- Per session: the track views are per session id in the store (ADR-0106), as
  before; the Mix-only keys are cleared when a session opens or a strip is
  added or removed, as before.
- Selection was checked: `ChannelStrip` and `TrackHeader` both read
  `session.selectedTracks`; there is no window-local copy.
- The Groups list: a second `GroupsList` in the Mix window's left column,
  open by the same rule as in Edit (window width of 1600 or more) and by the
  same session state (`groupsListOpen`), so the window.groups_list command and
  the "Groups" button next to Group / Suspend / Ungroup open both. The tag
  menu and the Edit Group dialog stay one each, in `Main.qml`.
- Group colour: `GroupTags.barColour` is the palette colour of the first group
  in list order that is switched on, else the first group, -1 for none. The
  Edit header draws it on the leading edge of the name row, beside the
  track's own colour strip; the Mix strip along the top edge of the name
  plate. The name text keeps its colour, so contrast is the same in every theme.
- The `ChannelStrip` warning "Unable to assign [undefined] to double": the
  Master strip (`track` -1) read `mixer.trims[-1]`, which is `undefined`.
  The guard now requires `track >= 0`.

## Consequences
Hiding a track in the Mix window now hides it in Edit; before, the two
windows kept separate sets. A session reopened on this machine keeps its
hidden tracks in both windows (ADR-0106), where the Mix window used to show
all of them again. Persisting hidden tracks in the session file stays out
(a format change, a contract of its own).
