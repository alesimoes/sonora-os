# Context: UI

Local CI context: `sonora-ui`. Agent: ui-engineer (look: visual-designer).

## Where
- `ui/qt/src`, `ui/qt/qml`, `ui/qt/tests` (Qt 6 shell), `ui/client`
  (engine link), `ui/keymap`, `ui/tui`; command maps in `keymaps/`.
- Screenshots: `docs/images`.

## Bound by
- ADR-0006: Qt 6, custom GPU scene-graph items for meters/timeline; the UI
  pulls at 60 Hz, the audio thread never pushes.
- ADR-0010: kiosk compositor (labwc); editors are floating windows.
- ADR-0007: UI is a separate process from the engine; talks through
  `contracts/api`.

## Build and test
- `ctest -L ui`; build with `tools/build-slot.sh tools/build-ui.sh` (ccache).
- The slice's check is the micro build. With the wait for the lock a UI run
  can pass the 10-minute tool limit, so run it detached and collect it:
  `tools/build-slot.sh --detach tools/micro-build.sh --image ui --no-rtsan`,
  then `tools/build-wait.sh` (exit 75: still running, call it again; any
  other exit is the build's). `--files-from F` with the slice's own paths
  keeps it to the targets they reach. Lines `micro-build: phase ...` say where
  the time went (lock-queue, volumes, configure, build, test).
- Gate: `ui/` and `keymaps/` touch only the ui context.

## Traps
- Generated screenshots are not committed (owner, 2026-11-13): they conflicted
  between PRs and outran the command cap; `docs/images/sonora-ui-*.png` is ignored.
  Check your scene renders by shooting it alone from your build tree
  (`sonora-ui --fake-engine --scene NAME --screenshot ...`); never commit it.
- Do not own model/session logic; it lives in `common/model`.
- Keep QML/C++ files under ~500 lines (`.claude/rules/code-structure.md`).
- Bounce Source vs Stems (ADR-0263): with "mix.bounce.source" the window sends mix.bounce source=/each=; the old Export Stems block (mix.stems) shows only for an engine without it. A non-Main source renders offline only.
- Dialog polish (ui.usability_pass_1): `KindBadge.qml` is the 16 px track-kind badge (tokens `kind*` in theme.h); Preferences has tabs Audio/Session/Display/Editing (`tab` property, resets to Audio on open); the Insert panel folds three "no data" meters into one line and keeps Remove (danger colour) apart from Editor.
- The one top bar is `CompactToolbar.qml` (ADR-0250, 36 px / 14 px folded): new buttons are `ToolIconButton`
  over an SVG in `ui/qt/icons` (the CMake glob picks it up). Alarms stay in the bar, never only in
  `ToolbarOverflow`. Test: `ui_compact_toolbar`.
- Insert panel (ADR-0304): a cell never has a constant height (`InsertParamCell` takes it from its content); a choice is segments or a drop-down by `choose_choice_style` in C++, never a wrapped button grid. Test: `ui_insert_panel_layout` (add a catalog shape there for a new control kind).
- Multiband panel (ADR-0308, U1): a plug-in whose `PluginInfo::layout.kind` is Bands gets `BandPanel.qml` (crossover strip `BandStrip.qml` with `BandHandle.qml`, one `BandColumn.qml` per ACTIVE band, `BandGrBar.qml`) in place of the generic sections; never test a plug-in id. The data is `InsertModel::panelBands` (live, rebuilt on every value) and `panelBandGlobals` (static, changes only with the parameter set), built by `band_view.cpp`; words and the 1/3-octave limit are `band_text.cpp`. Traps: a Repeater over a band list rebuilds every delegate on each value and drops the knob under the hand, so the band Repeaters take a count, never the list; the band GR meters and the response curve are left out of `panelMeters`/`panelCurves` and the graph kind is "none" for a banded plug-in, so `InsertTelemetry.qml` stays untouched. Tests: `ui_band_text`, `ui_multiband_panel`.
