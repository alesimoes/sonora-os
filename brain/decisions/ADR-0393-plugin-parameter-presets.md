# ADR-0393: Presets of the native plug-ins, parameters by id

Status: Accepted (plugin-engineer, owner's request of 2026-12-27).

## Summary

Every native plug-in has presets in the insert panel: factory ones, shipped
as one data file per processor (`plugins/native/<name>/presets.json`), and the
user's, saved, replaced and deleted there. A preset is a name, an instrument
and parameter values by stable id, nothing else. A parameter it does not name
goes to its default; an id the plug-in lacks is ignored; bypass, quality, the
external key and momentary buttons are never touched. Loading is one
undo step that restores the values (`model::PresetSteps`), an exception to
"plug-in values never undo" next to ADR-0366's. No protocol, session or plug-in
format changes. The first 135 presets (23 plug-ins) are starting points that
nobody has listened to or level-checked yet.

## Context

The reference-gear research of 2026-12-27 put presets first in its list: no
plug-in had any. What existed does not fit: ADR-0330 stores whole chains with
targets and provenance, and ADR-0029 stores opaque plug-in states in the
engine for any plug-in, built but reached by no command. Its §7, an undo step
for a preset load, was open. A state blob also carries what a preset must not
(quality, files, learned data), and cannot be written by hand or reviewed.

## Decision

1. **Data.** Format `sonora.plugin-preset/1` (`common/presets/param_preset.h`),
   read strictly. Values are in the parameter table's units; a choice is its
   step. `keep` lists ids that belong to the song (AS Tuner's key, scale and
   reference): no preset of that plug-in holds or sets them.
2. **Discovery.** CMake globs `plugins/native/*/presets.json` and compiles the
   files into the interface. A plug-in gains presets by adding its file.
   Without one, its bar still saves the user's.
3. **User tier.** `<data dir>/plugin-presets/<name>/<hash>.json`, one preset a
   file, written atomically through ADR-0330's `PresetFiles` seam. Apart from
   ADR-0029's `presets/`, which stays the engine's. The interface owns these
   files: they are values it can already set, so the engine has no part in it.
   A name is replaced only when asked; a factory name is refused; a file that
   cannot be read is named in the menu and hides nothing else.
4. **Undo.** A load is a `Compound` labelled `Preset: <name>` of exactly two
   `SetInsertParams` on one insert, the values before and the values after.
   That shape makes an undo step (`is_preset_step`). Whoever holds the document
   remembers it by revision and, on Undo or Redo, applies the values after the
   step has moved, in a second update, as the Mix Assistant's receipt does. If
   a value was moved by hand since, the step moves and the values stay: a hand
   move is never overwritten. The memory is the engine's, per session: after a
   restart or a reopened session an old step no longer carries values.
5. **Scope.** The LV2 bundles of our own processors, which the interface hosts.
   A VST3's values are normalised under numeric keys, so ours in that format
   and every third-party plug-in show no bar. ADR-0029 stays the way for those.
6. **Names.** Ours, by instrument and use. No maker, model, artist or song, and
   nothing copied from another product's presets (ADR-0004, ADR-0011).

## Consequences

- `native_factory_presets` checks every file against the real parameter tables,
  so renaming an id, or narrowing a range, fails until its presets follow.
- AS Amp and AS Cab have theirs since the circuit voices (ADR-0392); the other
  rebuilt plug-ins ship no file yet: de-esser, tube EQ,
  stereo lock, bass mono, mastering, multiband, reverb, delay, chorus.
- The research note asks for a listening pass and a level check (output within
  1 dB) before a preset ships. That has not been done; the values need it.
- A preset that sets a reconfiguring parameter (a limiter's look-ahead) changes
  the track's latency, and the plug-in restarts, as when the control is moved.
- Two names of the research list became plainer because they promised a figure
  nobody measured ("Bus 2 %", "Mix Triode 1 %"), and AS Gate's key low-pass
  sits at 500 Hz, its lowest, where the note asked for 200 and 400.
