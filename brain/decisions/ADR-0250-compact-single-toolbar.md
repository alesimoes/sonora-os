# ADR-0250: Compact single toolbar

Status: Accepted (2026-11-15; owner request, plan `planning/plans/ui.compact_toolbar.md`)

## Summary
One bar, `Theme.barHeight` = 36 px, replaces the 64 px Transport bar and the
40 px Edit toolbar: chrome above the rulers falls from 104 px to 36 px. It is
built from 28x28 SVG icon buttons (`ui/qt/icons`), four text menus, a sunken
inline counter, and two value-plus-chevron dropdowns (Grid, Nudge). The
chevron at the right folds it to a 14 px strip (`Theme.barCollapsedHeight`).
Alarms never live only in the overflow menu. On the desktop the main window
is frameless and the bar carries minimize, maximize/restore and close.

## Context
The owner (2026-11-15): the top bar is too big; icons like Pro Tools, more
compact, Logic-level polish. Workflow only is followed (tool order, mode
names, ADR-0004); every drawing is original (`ui/qt/icons/README.md`).

## Decision
1. **Budget.** 36 px expanded, 14 px collapsed. `toolbarHeight` (40) stays for
   the Edit window's Sample panel. Both windows start at the bar's bottom
   (plus the banner); the Edit rulers anchor to the top of the Edit window.
2. **What is in the bar** (left to right): window icons; File, Open, Edit,
   Track, Setup text buttons; rewind, stop, play, record; counter, loop, loop
   record, punch, and (only while on) quick punch and input-only; the four
   edit modes; the seven tools; Grid and Nudge dropdowns; on the right: engine
   state, health text, dropout badge, Take, the overflow button, the collapse
   chevron, and the window controls.
3. **Overflow ("...")**: fade and crossfade shapes, zoom, varispeed, tempo,
   selection fields (inline instead above 1600 px), keys profile, render path,
   session name; and Zoomer and Scrubber below 1400 px. At 1280 px the bar fits
   with the Take field dropped; with the two record-mode chips on, or with
   window controls, the counter's format label and Open (which File has too)
   give their room (`tight`).
4. **Alarms never hide**: the xrun/overrun badge (hidden at zero, red with the
   count above), health text, "NO ENGINE", the record refusal popup and the
   banner are in the bar, and the badge and record dot are in the folded strip.
5. **Icons**: SVG, 24x24, `currentColor`. Qt draws `currentColor` black, so
   the `Icon` item (`icon_item.cpp`) writes the Theme colour (idle, hover,
   active, record) into the SVG text and rasterises it with the Qt SVG plugin
   at the device pixel ratio, cached by name, colour and size. A shader tint
   (`MultiEffect`) was tried first and dropped: colorization keeps lightness,
   so black stays black on a real GPU. `Icon` paints with QPainter, so it
   draws the same on OpenGL and the software scene graph. The image needs
   the SVG image plugin (`libqt6svg6`), added to the package list and
   `Dockerfile.ui`.
6. **Tooltips** read "Name (key)" with the key of the ACTIVE profile
   (`ShellModel.keyFor`); Stop shows none (it shares Space with Play).
7. **Collapse** is UI-local and not persisted; keys keep working.
8. **Frameless desktop window.** Outside `--kiosk` the main window sets
   `Qt.FramelessWindowHint`; the bar's empty area drags it (`startSystemMove`),
   a double click toggles maximize, thin edge strips resize it
   (`startSystemResize`), and the three controls sit after the collapse
   chevron. The kiosk is untouched: no flag is set, and the compositor still
   maximizes the window; the controls show only on a frameless window, so the
   appliance never gets a close button.

## Consequences
`TransportBar.qml` and `NudgeButton.qml` are gone. `SessionModel` gains
`gridValues/nudgeValues/setGridValue/setNudgeValue` for the dropdowns. A bar
that no longer fits at 1280 px with every optional chip lit is the cost of
36 px; the overflow menu is the pressure valve.
