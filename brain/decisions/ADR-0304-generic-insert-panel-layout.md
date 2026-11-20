# ADR-0304: Generic Insert panel layout: cells from content, column grid, drop-down above six choices, resizable width

Status: Accepted (2026-11-20; plan planning/plans/ui.insert_panel_layout.md)

No protocol, session format or engine contract change: all of it is interface
state. `ParamInfo`, `PluginParam::steps` and `labels` are read as they are.

## Summary
The generic Insert panel laid every control out in a cell of fixed height
(36 px for a row of choices, 108 px for a knob). The delay's 18 note values
wrapped to three rows of buttons, about 78 px, inside a 36 px cell and spilled
over the rows above and below; names were cut with no tooltip; a toggle took a
whole 84 x 108 cell. The panel now lays out from what is in each cell.

## Decision
- A cell (`InsertParamCell.qml`) is as tall as its content (name, control,
  readout) and never a constant. The name wraps to two lines and only then is
  elided, with a tooltip carrying it whole. A readout is never elided: the
  section widens its cells for the widest readout it has shown, up to
  `Theme.insertCellMax` (132 px), and the text shrinks only below 10 px.
- A section (`InsertParamSection.qml`) is a heading that folds its body, and a
  `Flow` of cells in `floor(width / cellMin)` equal columns (`insertCellMin`
  88 px). A choice takes a whole row. Folded state is remembered by plug-in kind
  (its catalog id) and section name.
- A choice is drawn by `panel_layout.h`'s `choose_choice_style`, in C++ and
  not in QML: at most 6 steps and at most 30 label characters in all gives
  segments (`ChoiceSegments.qml`, each segment a share of the row by label
  length); anything else a drop-down (`ChoiceDropDown.qml`): the current label,
  a list over the panel, Up and Down and the wheel step it. Never a wrapped
  grid of buttons. The model publishes it as `choiceStyle` on each parameter.
- The panel's width is set by dragging its left edge, clamped to 360..720 px
  (`insertPanelMinWidth`, `insertPanelMaxWidth`; default 456) and remembered.
  Width and folded sections go through `PanelSettings` (QSettings keys
  `insertPanel/width`, `insertPanel/<kind>/<section>`); a test injects the
  in-memory one. These are interface preferences, not session state: they do
  not reset when a session opens.
- `objectName`s are kept (`param_`, `knob_`, `toggle_`, `choice_<key>_<i>` for
  segments) and the drop-down adds `choicebox_<key>` and `choiceitem_<key>_<i>`.

## Consequences
- `ui_insert_panel_layout` measures rectangles (no overlap, no clipped text,
  content-sized height, nothing past the width) on catalogs shaped like the
  native plug-ins, at 360, 456 and 720 px. A custom panel (multiband) builds on
  these cells and the drop-down instead of re-implementing them.
- Not done: the cell's name beside its control on a wide row (always above),
  a descriptor hint for a span or for sections collapsed by default.
