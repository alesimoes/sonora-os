# ADR-0249: Insert picker: slot-format filter and category groups

Status: Accepted (2026-11-15; plan `ui.plugin_picker_filter_groups`)

## Summary
The insert chooser lists only the plugins that fit the strip it opens on
(a mono track lists mono plugins, a stereo track stereo ones) and groups them
under fixed headings: Dynamics, EQ, Distortion/Saturation, Reverb, Delay,
Modulation, Utility/Analysis, Instruments, Other. Both are pure functions of
the catalog entry (`api::PluginInfo`) and the strip's channel count, in
`ui/qt/src/plugin_groups.{h,cpp}`: `group_of` and `fits`. A footer toggle,
"Show all formats", lists the hidden plugins dimmed with the refusal text.
No contract change.

## Context
The chooser listed the whole catalog and refused a wrong-width plugin only
after the click. With the native bundles in both widths (`sonora-X-mono` and
`sonora-X`) a mono track showed every plugin twice. The owner asked that a
mono track list only mono plugins, grouped by kind.

## Decision
1. One width rule, `fits(p, channels)`: usable, and inputs and outputs both
   equal the channel count. `InsertController::refusal` is its negation with
   the reason, so the list, the click and the engine's refusal agree. A
   mono-in/stereo-out plugin is not offered; it shows only under "Show all
   formats". The engine still refuses a wrong-width AddInsert.
2. The group comes from the plugin's declared classes (LV2 class labels, VST3
   sub-categories). The first label of its list the table knows wins, any
   case; VST3's "Fx" is ignored; none known is Other.

   | Group | Labels |
   |---|---|
   | Dynamics | Dynamics, Compressor, Limiter, Gate, Expander |
   | EQ | EQ, Equaliser, Filter |
   | Distortion/Saturation | Distortion, Waveshaper, Simulator, Saturator |
   | Reverb | Reverb |
   | Delay | Delay, Echo |
   | Modulation | Modulation, Modulator, Chorus, Flanger, Phaser, Tremolo, Pitch, Pitch Shift, Spatial |
   | Utility/Analysis | Utility, Tools, Analyzer, Analysis, Meter, Mastering |
   | Instruments | Instrument, Synth, Generator |

   "Pitch Shift" and "Tools" are what the native VST3 bundles declare where
   their LV2 class says Pitch and Utility.
3. `InsertController::browse(group, search, track, show_all)` returns rows in
   group order, by name inside a group; `categories(track, show_all)` the
   groups present. `InsertModel` holds the "Show all formats" state and turns
   it off each time the chooser opens, so a refusal is never hidden by a
   setting left over from another strip.
4. A test reads every native bundle's `LV2_CATEGORY` and `VST3_CATEGORIES`
   and fails when one lands in Other: a plugin shipped without a class is
   caught at build time.

## Consequences
Third-party plugins whose classes are outside the table sit under Other.
The Plugin Manager keeps its own category filter. The chooser code moved to
`insert_chooser.cpp` to keep `insert_controller.cpp` under its size guide.
