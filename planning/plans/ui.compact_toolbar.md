# Plan: ui.compact_toolbar - one compact icon toolbar instead of two bars

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15
Owner request (2026-11-15): win vertical space; the top bar is too big; icons
like Pro Tools, more compact, elegant, Logic-level. Not on origin/main
(`git log origin/main -S CompactToolbar` is empty).

## 1. Goal and user experience  (architect)

Measured from the QML and `ui/qt/src/theme.h` (px, logical):

| Bar | Where | Height today |
|---|---|---|
| Transport bar | `TransportBar.qml`, `Theme.transportHeight` | 64 (+3 shadow) |
| Edit toolbar | `EditWindow.qml` lines 40-185, `Theme.toolbarHeight` | 40 |
| Rulers (Edit window) | `Theme.rulerHeight`, one per ruler kind, plus conductor rulers | 20 each, stay |
| Sample panel (Edit, when shown) | `EditWindow.qml` ~368, `Theme.toolbarHeight` | 40, stays, own item |
| Footer | `Main.qml` ~326, status line + repairs | about 26 minimum, stays |
| Banner | loud conditions only | 0 normally |

Chrome above the rulers today: 64 + 40 = 104 px (about 9.6 % of 1080). The
Transport bar holds: Edit|Mix, Transport, File/Open/Edit/Track/Setup menus,
four transport buttons, a 320x54 counter box, loop/punch toggles, record
state + Take/xruns/disk overruns, and a three-line right block (health, keys
profile, render path). The Edit toolbar holds modes, tools, grid, nudge, fade
shapes, zoom, start/end/length, session name.

Target: ONE bar, `Theme.barHeight = 36` px (a new constant; `toolbarHeight`
stays 40 for the sample panel). Chrome above the rulers falls from 104 to 36:
68 px recovered (6.3 % of 1080; 9.4 % of 720).

Layout, left to right, at 1280 px minimum (every group a `Row` of 28x28 icon
buttons, 4 px gap, 1 px hairline between groups):
1. Window: Edit | Mix icons, Transport-window icon.
2. Menus as 24 px text buttons File / Edit / Track / Setup (Open stays in
   File; its `openButton` objectName is kept on a toolbar icon).
3. Transport: rewind, stop, play, record icons (record keeps its alarm red;
   the refusal text shows in a popup under the bar, as today).
4. Counter: inline 28 px sunken field (main counter; click cycles the format
   as now); loop, loop-record, punch, quick-punch, input-only as small icon
   toggles.
5. Edit modes: Shuffle, Slip, Spot, Grid icons (F1-F4).
6. Tools: Zoomer, Trim, Selector, Grabber, Scrubber, Pencil, Smart (F5-F10,
   Ctrl+7), the order Pro Tools uses.
7. Grid and Nudge: two compact dropdown fields (value + chevron); click
   opens a popup list (replaces cycle-on-click).
8. Right edge: xrun/overrun badge (hidden at zero, red with the count above
   zero; Take number beside it), overflow "..." menu, collapse chevron.
   Overflow menu: fade/crossfade shapes, zoom - and +, start/end/length,
   keys profile, render path, meter rate (the old three-line block).
   Start/End/Length show inline as one 11 px line when the window is wider
   than 1600 px. The session name moves to the window title; if there is no
   title it sits in the overflow menu.

Loud conditions never hide: the banner is unchanged; the xrun/overrun badge,
engine-dead state and record refusal stay visible in the bar and in the
collapsed strip. Losing a take is the worst outcome, so no alarm lives only
inside the overflow menu.

Tooltips: every icon shows "Name (key)", the key read from the active keymap
profile, so the Logic profile shows Logic keys; no wall-clock in tests.

Collapse: the chevron (and a UI-local `toolbarCollapsed` property, no key in
v1) folds the bar to a 14 px strip: chevron, record dot, xrun badge, main
counter text. Transport keys keep working. Not persisted in v1 (default;
avoids a contract).

Icons: SVG, 24x24 viewBox, 1.5 px stroke, single colour; shown as
`Image { sourceSize }` at size times devicePixelRatio so they stay sharp at
HiDPI, tinted with Theme colours (active = accent, idle = textSecondary,
hover = text). Original drawings: nothing traced from any product's icons;
Pro Tools workflow (tool order, mode names) only.

Out of scope: Mix window chrome, the footer, the ruler stack, the sample
panel, the floating Transport window, persisting collapse, a customisable
toolbar, icon themes.
Acceptance: at 1280x720 and 1920x1080 the bar is 36 px and nothing overlaps
or clips (screenshots by the daemon via `shots.py`, not committed by agents);
Edit and Mix windows both start at y = 36 (+ banner); the rulers move up 68 px.

## 2. Design  (visual-designer)

Deliverables: `ui/qt/icons/*.svg` (about 30: 4 modes, 7 tools, transport,
loop/punch, window, chevron, collapse, overflow, xrun) and
`ui/qt/icons/README.md` = spec (grid, stroke, states, sizes 28/24/16, tooltip
text with keys, group order of section 1, 36/14 px bar anatomy, colours only
from Theme tokens) plus the licence note: drawn from scratch for this
project, GPL-3.0-or-later like the repo; nothing traced or derived from Pro
Tools, Logic or any other assets or screenshots (ADR-0011).
Do not add the SVGs to the QML resource list; the engineer does.
Acceptance: `xmllint --noout ui/qt/icons/*.svg` passes; each is 24x24
viewBox, no raster, no `<text>`, colour only `currentColor`; each file is in
the README table with its command and default key.

## 3. Contracts and integrations  (architect + owner engineer)

N/A for wire and model: layout only. Every button calls `shell.invoke` with a
command that exists (`edit.mode.*`, `tool.zoom|trim|select|grab|scrub|
pencil|smart`, `window.*`, `zoom.*`). Collapse is a UI-local property.
ADR: ADR-0250 "Compact single toolbar" (reserved), written in slice 2 and
travelling with the code: 36/14 px budget, what moves to overflow, alarms
never in overflow, icon rules, collapse not persisted.
Reserved numbers: ADR-0250; no protocol or format change.

## 4. DAW core  (rt-engineer)
N/A - no engine, model or RT change.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - none.

## 6. UI  (ui-engineer)

Deliverables / paths:
- New `ui/qt/qml/CompactToolbar.qml` (the bar), `ToolIconButton.qml` (icon,
  active/hover, tooltip), `ToolbarDropdown.qml` (grid/nudge),
  `ToolbarOverflow.qml`. Each under ~300 lines.
- `Main.qml` top only: replace `TransportBar { id: transport }` with
  `CompactToolbar { id: transport }` (id kept so the banner anchor and menu
  wiring do not change); add `toolbarCollapsed`. Nothing else in the file
  (already far past 500 lines; net change must be negative).
- `EditWindow.qml`: delete the toolbar Rectangle (lines ~39-185) and anchor
  `rulers` to `parent.top`. Touch nothing below (the track header region is
  being edited by ui.track_input_selector).
- `TransportBar.qml`: delete once unreferenced, or keep only if
  CompactToolbar reuses it; no dead file left.
- `ui/qt/src/theme.h`, `theme_object.h`: `kBarHeight = 36`,
  `kBarCollapsedHeight = 14` and their properties.
- Register QML and icons in `ui/qt/CMakeLists.txt`.
- ADR-0250, INDEX line, a note in `.claude/context/ui.md`.
Keep these objectNames: `transportButton`, `fileMenuButton`, `openButton`,
`editMenuButton`, `trackMenuButton`, `setupMenuButton`, `barRecord`,
`barLoop`, `barLoopRecord`, `barPunch`, `barQuickPunch`, `barInputOnly`,
`mainCounter`, `mainCounterCaption`, `recordRefusal`, `recordRefusalText`,
`fadeShape`, `crossfadeShape`, `banner`, `bannerText`. `sessionName` stays
(in overflow) only if the window title is not available.
Icon tint: `MultiEffect` colorization if the image's Qt is 6.5+, else two
pre-coloured SVG variants (assumption, section 12).
Acceptance: `tools/build-slot.sh tools/micro-build.sh` builds the diff;
`ctest -L ui` passes; the bar is 36 px at 1280.

## 7. Tests  (tester)

Deliverables in `ui/qt/tests/` (label `ui`): bar height equals
`Theme.barHeight`; every kept objectName exists; each icon button invokes its
command (fake shell records it); active mode/tool shows active; collapse folds
to `barCollapsedHeight` and keeps the record dot, xrun badge and counter; the
xrun badge shows count > 0 outside the overflow; Edit rulers start at the top
of the body; grid dropdown picks a value. No wall-clock waits (tooltip tested
through its `visible` binding with a forced hover state). Existing tests that
assert the removed toolbar's geometry are updated in the same slice.
Run: `ctest -L ui` through `tools/build-slot.sh`.
Acceptance: new tests fail on the old layout and pass on the new one.

## 8. QA  (tester)
1280x720 and 1920x1080 at 100 % and 200 % scale: no clipped or overlapping
icons; every icon works with the Pro Tools and Logic profiles and its tooltip
shows that profile's key; record, stop, loop, punch; collapse and expand
while recording; xrun badge turns red on an injected overrun; engine dead
shows the banner and the bar's dead state; Mix window shows the same bar.
Screenshots are the daemon's, not committed by agents.

## 9. Quality checks
No sanitizer or RT change. Review focus: every icon-only control has a
tooltip and an accessible name; alarms never only in overflow; no new file
past ~500 lines; the README licence note. Docs: `.claude/context/ui.md`,
ADR-0250, INDEX.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
One feature, one PR. Slice 2 starts after `ui.track_input_selector` merges
(both edit `EditWindow.qml`, different regions; if still open, start anyway
and rebase, the regions do not overlap). `ui.plugin_picker_filter_groups`
(`PluginBrowser.qml`, `InsertController`) does not overlap: no sequencing.
Slice 1 and the test skeleton run in parallel; slice 2 starts from slice 1.

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| 1 Icon set, spec, licence | visual-designer | M | low | sonnet | sub/ui.compact_toolbar/icons | origin/main | `ui/qt/icons/*` |
| 2 Toolbar QML, theme consts, ADR-0250 | ui-engineer | L | med | sonnet | sub/ui.compact_toolbar/qml | slice 1 | `ui/qt/qml/CompactToolbar.qml` and siblings, `Main.qml` top, `EditWindow.qml` top, `ui/qt/src/theme*.h`, `ui/qt/CMakeLists.txt`, ADR-0250, `brain/INDEX.md` |
| 3 Tests | tester | M | low | sonnet | sub/ui.compact_toolbar/tests | slice 2 | `ui/qt/tests/*` |

Integrator: named by the lead (sonnet).
Single PR title: ui.compact_toolbar: one 36 px icon toolbar replaces the transport and edit bars

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Bar height | 36 px; 32 only if the designer shows 24 px icons still read well |
| Do all groups fit at 1280 px? | Yes with the overflow; if not, move Zoomer and Scrubber to overflow before dropping anything else |
| Qt in the image supports `MultiEffect` colorization? (unverified) | Researcher: print the Qt version and render a tinted SVG; else pre-coloured SVG variants |
| SVG sharp at 200 % scale? (unverified) | `sourceSize = size * devicePixelRatio`; a 2x daemon screenshot settles it |
| Persist collapse? | No in v1 |
| Session name | Window title; overflow if none |
| Hide the menus ("no bar")? | No: four text menus stay; collapse gives the "no bar" case |
| Fade shapes, zoom +/- | Overflow; zoom keys unchanged |

## 13. Done =
- [ ] contract PR merged (N/A, none)
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
