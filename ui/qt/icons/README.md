# Toolbar icons

Icon set for the compact single toolbar (`planning/plans/ui.compact_toolbar.md`,
ADR-0250). 36 SVGs, one file per control (the four `group-*` ones are the groups list's eye and chain, ui.group_override_modifier: original, GPL-3.0-or-later).

## Licence

Drawn from scratch for this project, GPL-3.0-or-later like the repo. Nothing
is traced from, or derived from, the icons, screenshots or assets of Pro Tools,
Logic or any other product (ADR-0011, `.claude/rules/design-faceplates.md`).
Only the workflow (tool order, mode names) follows Pro Tools. No fonts are
used: there is no `<text>` in any file.

## Drawing rules

- `viewBox="0 0 24 24"`, 2 px safe margin, shapes centred on (12, 12).
- Outline icons: 1.5 px stroke, round caps and joins, `fill="none"`.
  Solid icons (transport glyphs, small dots): `fill="currentColor"`.
- One colour: `currentColor` only. No raster, no gradient, no opacity.
  The UI tints them (see States); never hard-code a colour in a file.
- Pixel-snap: strokes on whole or half pixel centres at 24 px, so they stay
  crisp at 1x; at 2x the UI renders the SVG at 48 px (below).

## Sizes

| Use | Icon px | Button px (hit target) |
|---|---|---|
| Toolbar button (default) | 24 | 28x28 |
| Overflow menu rows, popups | 16 | 24x24 |
| Dropdown chevron, badge glyph | 16 | inline |

Load as `Image { sourceSize: Qt.size(size * dpr, size * dpr) }` with
`size` 24 or 16 and `dpr` = `Screen.devicePixelRatio`, so a 200 % display
rasterises at 48 / 32 px. At 16 px the 1.5 px stroke is about 1 px: acceptable
for chevrons, dots and zoom; keep the 24 px size for everything else.
Do not add the SVGs to a resource list here; slice 2 registers them.

## States and colours (Theme tokens only)

| State | Token |
|---|---|
| idle | `Theme.textSecondary` |
| hover | `Theme.text` |
| active (mode, tool, window, toggle on) | `Theme.accent` |
| disabled / not implemented | `Theme.textSecondary` at the theme's disabled alpha |
| record, punch, loop-record when on; xrun above 0 | `Theme.record` |
| active background | `Theme.accent` at the theme's soft-fill alpha, radius 4 |

The UI's `Icon` item writes the colour into the SVG text; do not fork the drawings.

## Bar anatomy

- Expanded: `Theme.barHeight` = 36 px. Buttons 28x28 vertically centred (4 px
  above and below), 4 px gap inside a group, 1 px hairline (`Theme.border`)
  between groups with 8 px either side. Left and right padding 8 px.
- Collapsed: `Theme.barCollapsedHeight` = 14 px strip: chevron-down (expand)
  at 12 px, record dot, xrun badge, counter text at `Theme.textCaption`.
- Tooltip text is `Name (key)`, the key read from the active keymap profile
  (Pro Tools or Logic), so the table below lists the Pro Tools default only.
  A control with no key shows just `Name`. Every icon button also needs an
  accessible name equal to Name.

## Group order (left to right) and icon table

| Group | File | Name (tooltip) | Command | Pro Tools default key |
|---|---|---|---|---|
| 1 Window | `window-edit.svg` | Edit window | `window.toggle_mix_edit` | Ctrl+= |
| 1 Window | `window-mix.svg` | Mix window | `window.toggle_mix_edit` | Ctrl+= |
| 1 Window | `window-transport.svg` | Transport window | `window.transport` | Ctrl+Num1 |
| 3 Transport | `rewind.svg` | Return to zero | `transport.return_to_zero` | Return |
| 3 Transport | `stop.svg` | Stop | `transport.stop` | Space |
| 3 Transport | `play.svg` | Play | `transport.toggle_play` | Space |
| 3 Transport | `record.svg` | Record | `transport.record` | Ctrl+Space |
| 4 Counter | `loop.svg` | Loop playback | `transport.toggle_loop` (`transport.toggle_cycle` in cycle mode) | Ctrl+Shift+L |
| 4 Counter | `loop-record.svg` | Loop record | `transport.toggle_loop_record` | Alt+L |
| 4 Counter | `punch.svg` | Punch range | `transport.punch_selection` / `transport.clear_punch` | none |
| 4 Counter | `quick-punch.svg` | QuickPunch | `transport.toggle_quick_punch` | Ctrl+Shift+P |
| 4 Counter | `input-only.svg` | Input only monitoring | `transport.toggle_input_only` | Alt+K |
| 5 Edit modes | `mode-shuffle.svg` | Shuffle | `edit.mode.shuffle` | F1 |
| 5 Edit modes | `mode-slip.svg` | Slip | `edit.mode.slip` | F2 |
| 5 Edit modes | `mode-spot.svg` | Spot | `edit.mode.spot` | F3 |
| 5 Edit modes | `mode-grid.svg` | Grid | `edit.mode.grid` | F4 |
| 6 Tools | `tool-zoomer.svg` | Zoomer | `tool.zoom` | F5 |
| 6 Tools | `tool-trim.svg` | Trimmer | `tool.trim` | F6 |
| 6 Tools | `tool-selector.svg` | Selector | `tool.select` | F7 |
| 6 Tools | `tool-grabber.svg` | Grabber | `tool.grab` | F8 |
| 6 Tools | `tool-scrubber.svg` | Scrubber | `tool.scrub` | F9 |
| 6 Tools | `tool-pencil.svg` | Pencil | `tool.pencil` | F10 |
| 6 Tools | `tool-smart.svg` | Smart tool | `tool.smart` | Ctrl+7 |
| 8 Right edge | `xrun.svg` | Dropouts (xruns / disk overruns) | none (status, opens nothing) | none |
| 8 Right edge | `overflow.svg` | More | none (opens the overflow menu) | none |
| 8 Right edge | `chevron-up.svg` | Collapse toolbar | UI-local `toolbarCollapsed` | none |
| 8 Right edge / 7 dropdowns | `chevron-down.svg` | Expand toolbar (collapsed strip) / open Grid, Nudge list | UI-local | none |
| 8 Right edge (frameless desktop window only) | `window-minimize.svg` | Minimize | none | none |
| 8 Right edge (frameless desktop window only) | `window-maximize.svg` | Maximize / Restore | none | none |
| 8 Right edge (frameless desktop window only) | `window-close.svg` | Close | none | none |
| Overflow menu | `zoom-in.svg` | Zoom in | `zoom.in` | Ctrl+] |
| Overflow menu | `zoom-out.svg` | Zoom out | `zoom.out` | Ctrl+[ |

Notes for the engineer:

- Edit and Mix are one toggle command: the button for the window that is not
  showing invokes it; the showing one is active (accent). Match the current
  the old TransportBar behaviour.
- Stop and Play share the Space key in Pro Tools; the tooltip shows the key on
  Play only, and Stop shows no key if the profile has none for `transport.stop`.
- `xrun.svg` is hidden at zero and drawn in `Theme.record` with the count
  beside it (11 px, `Theme.textCaption`) above zero. It is never only in the
  overflow menu.
- Menus File / Edit / Track / Setup are text buttons (24 px high), no icons.
- Grid and Nudge are value-plus-chevron fields; the chevron is
  `chevron-down.svg` at 16 px.
- Fade and crossfade shapes in the overflow menu keep their existing glyphs.

## Not verified

- Rendering through Qt's SVG image plugin (stroke joins, `currentColor`):
  checked here only with librsvg, which resolves `currentColor` from the
  parent `color` attribute. Qt's `QtSvg` resolves `currentColor` to black unless
  tinted, so the `Icon` item replaces it with the Theme colour before rendering.
- Legibility at 16 px and at 200 % scale on a real display.
- Logic profile keys: tooltips read them from the keymap at run time; this
  table lists only the Pro Tools defaults and was read from
  `keymaps/protools.json`, not run.
