# Plan: ui.plugin_panel_meters - the plug-in panel stops showing empty graphs

Status: draft   (owner complaint 2026-11-19, with a screenshot of "Sonora Tube Drive (mono)" NOT RUNNING)
Written by: ui-engineer   Dispatched by: owner request   Architect sign-off: pending
Grade: M, risk low-med (one screen). Tier: pleno.

## 1. Goal and user experience
A faulted or silent plug-in showed two big empty plots ("waiting for the plugin"), a "no data" line and
only then its controls. Now: no data, no plot; the panel leads with the reason and its actions; the
controls come next (disabled while not running, still visible); graphs follow, only with data, each with
a title and named axes. Out of scope: DSP, host protocol, meter data path, any wire change.
Acceptance: `ui_plugin_panel_meters` passes.

## 2. Design
Own look, Theme tokens only (`design-faceplates.md`). New `GraphFrame.qml`: overline title, the plot, a
caption "x: ... y: ... (note)". It takes zero height without data. One line ("Graphs and meters appear
when the plug-in publishes data") stands in for every empty graph and meter. Graphs go above the controls
only for a running plug-in with data (an EQ's nodes are dragged there); otherwise below them.

## 3. Contracts and integrations
N/A - UI only; reads the same model properties as before.

## 4. DAW core
N/A.

## 5. Plugins, DSP, host
N/A.

## 6. UI
`InsertTelemetry.qml` (the graphs and meters, extracted from `InsertPanel.qml`), `GraphFrame.qml`,
`InsertShapeGraphs.qml` (frames for harmonics, LFO, echoes). Graph names and axes come from the views'
own code: frequency response (Hz log, dB), transfer curve (input dB, output dB), added harmonics
(harmonic 2..8, dB below the fundamental), LFO shape (one cycle, -1..+1 times depth), echoes (0..4 s, dB),
gain-reduction history (last 4 s, 0..24 dB).
Meter notation: plug-in meters keep the engine's dB text; the GR bar keeps its 0..24 dB ticks. A
shared tick scale with the Mix strip meters is NOT done here (follow-up: it needs the strip meter scale
exposed as a component).

## 7. Tests
`ui/qt/tests/test_plugin_panel_meters.cpp` (label ui): no graph has height without data; the reason
line shows; controls above graphs and disabled when faulted, graphs first when running with data; each
graph has title and axis names.

## 8. QA
N/A - offscreen test only; no screenshot committed.

## 9. Quality checks
`tools/micro-build.sh --image ui --no-rtsan`; `tools/pre-pr.sh`.

## 10. Code standards
`InsertPanel.qml` shrinks below 500 lines by the extraction.

## 11. Dependencies and order
None.

## 12. Risks and open questions
Default taken: the controls are disabled (not hidden) while not running, so the fault's Retry stays the
way back. Open: mono/L-R labelling of plug-in meters needs the channel count in the meter info (wire).

## 13. Done =
Test green, PR open against main.
