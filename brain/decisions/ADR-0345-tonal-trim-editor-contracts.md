# ADR-0345: Tonal Trim editor contracts (file slot message, trim panel layout)

- Status: Proposed (contract). Travels with the contract PR of slice F1.
- Date: 2026-11-22
- Plan: `planning/plans/dsp.master_adaptive_eq.md` section 14
- Amends: ADR-0333 section "no protocol change" (true for the DSP, false for
  the editor), ADR-0029 amendment 2026-11-03 ("Not done here: the editor's
  file chooser"), ADR-0308 (adds a second layout kind)
- Protocol: 113 (112 was taken by #1204, ADR-0343, before this landed;
  re-checked 2026-11-22). Plugin host wire: 6 -> 7 (`contracts/plugin`;
  no open PR moves it, checked 2026-11-22).

## Context

Slice F (the Tonal Trim editor) stopped on three blockers. Each was checked
in the code on 2026-11-22:

1. **No UI channel to set a file slot.** `FileSlots` exists in the SDK
   (`native/files.h`) and session state carries `"files"` (ADR-0029 slice 2),
   but no message in `contracts/api` or `contracts/plugin` sets a slot from the
   UI; ADR-0029 says the chooser is "not done". The cabinet's IR is set only
   through preset/state load.
2. **The processor publishes no telemetry.** The wire already has what the
   plan needs: `PluginCurveInfo` + `kMaxPluginCurves` (2 x 128 points),
   up to 8 meters, `native::Telemetry`, `UiHints`. `tonaltrim/src/processor.cpp`
   never calls `Telemetry`, declares no `ui_hints()`, so the generated
   `descriptor.json` (made by the format generator from the parameter table
   and `UiHints`, `plugins/native/format/CMakeLists.txt`) has no curves and no
   meters. There is no hand-written descriptor file. No contract change.
3. **No layout kind for the trim faceplate.** `PluginLayoutKind` is
   `{None, Bands}` (`api/plugin_band_layout.h`, `kLastLayoutKind`). A generic
   panel cannot draw 24 bars, an applied-curve line, an excess lane and a
   ceiling lamp. The interface must not test a plug-in id (ADR-0308).

Also found: the processor's real parameter ids are `depth, range, speed,
tonal, low, high, stereo, match, target`; the faceplate spec proposes
`range_db, balance, low_hz, high_hz, stereo_mode, quality` and a 4-source
target (Neutral, Master Assistant, Reference, Preset). The processor has no
`quality` parameter and its `target` choice is Neutral/Warm/Open/File.

## Decision

1. **File slot message** (`api/plugin_files.h`, append-only):
   `plugin.file.set` {insert id, slot id string, absolute path; empty path =
   default}, answered by `CommandReply` (ok, or the load's error text; a
   failed load leaves the slot as it was). The engine forwards it to the
   plugin host as a new host-wire verb `SetFile` (host wire 7), which calls
   `FileSlots::load` on the host's control thread, then the engine runs the
   existing copy-and-hash path (ADR-0029 section 6) so the file is saved with
   the session. Read-back: `InsertInfo.files` lists
   `{slot id, name, extensions, current path or empty}` so the editor shows
   the current file. Undoable like a state change (one undo step).
2. **Trim layout kind**: `PluginLayoutKind::BandTrim = 2` (`kLastLayoutKind`
   = 2), declared in `api/plugin_trim_layout.h` as data: parameter keys of the
   depth/range/low/high controls, curve ids of "applied" and "excess", meter
   ids of "sat" and "trim_rms", the number of bars, the ceiling parameter key
   and the file-slot id of the target. The engine drops a hint it cannot
   check (as for Bands); the generic panel is the fallback, so a wrong hint
   costs the faceplate, never the plug-in.
3. **Telemetry: no wire change.** Slice F2 only declares and publishes
   (curves slot 0 "applied", 1 "excess", 24 points; meters `in`, `out`,
   `sat`, `trim_rms`, `ab_comp`; <= 8).
4. **Ids**: the processor's real ids win; the faceplate spec and the #1197
   doc are edited to them (F4). `quality` is not a parameter in v1 (Live
   only; High is a follow-up that needs the CPU measurement of plan section
   12). Target sources in v1 are the processor's four choices
   (Neutral/Warm/Open/File); "Master Assistant last report", "From
   reference" and "Preset" become JSON files the UI writes into the slot
   later (follow-up item, not blocked by this ADR).

### Contract as landed (F1, 2026-11-22)

What the F1 PR fixed where the decision above left a shape open:

- There is no `InsertInfo` message on main (an interface sees inserts
  through the model replica), so the read-back is a second command:
  `plugin.file.get` {insert model id} answers `insert.info`, the same text
  `plugin.file.set` answers on success. Both are line texts
  (`api/plugin_files.h`), like `about.info`: a format line, keys a later
  format may add, caps on every field. Capability `"plugin.files"`; neither
  command is announced by FakeEngine unless a test opts in.
- Paths are absolute (`/x`, `C:/x`, `C:\x`) or empty (the default). A
  slot declares lower-case extensions; `file_fits_slot` is the one rule.
- Host wire 7 has two messages (`contracts/plugin/set_file.h`): engine ->
  host `SetFile` {request, instance, slot, path} (type 10), host -> engine
  `FileSet` {request, instance, ok, text} (type 78). Only after Loaded;
  answered within kReplyTimeoutMs, like DescribeValue.
- The trim fields live in `PluginBandLayout::trim` (`PluginTrimLayout`,
  `api/plugin_trim_layout.h`), appended to the catalog entry on the wire,
  so `PluginInfo` keeps one `layout`. Required: depth, range, low and high
  parameters, the applied and excess curves, the sat and trim RMS meters,
  1..32 bars, a target slot id; the ceiling parameter is optional (the
  processor has none in v1). Band fields under BandTrim, and trim fields
  under None or Bands, are refused.
- Fakes: `fake_trim_plugin()` and `fake_trim_insert_files()` with
  FakeEngine `Config::insert_files` / `file_load_refusal`; the plug-in
  side's `tests/fake_file_host.h`. Conformance `check_plugin_files` checks
  the refusals every engine owes without needing an insert.

## Rationale

A slot is state and a plug-in file is a path: one message plus the existing
session-file machinery is the smallest channel, and it also serves the
cabinet's IR chooser later. A layout kind as data, like Bands, keeps the
rule "never test a plug-in id". Declaring telemetry needs no contract, so
it stays out of the contract PR and out of the bump.

## Consequences

- Protocol 113 and host wire 7: an older engine refuses at Hello as usual.
  No session, state or window format change (the `files` key exists).
- Three contexts touch the feature (contracts, native, engine, ui); the
  contract PR lands first (CLAUDE.md "contracts go first").
- The editor depends on the generated `descriptor.json`, so F2 must land
  before F4 can be exercised against the real plug-in; F4 tests use the fake.

## Alternatives rejected

- **Reuse `SetInsertState` with a `files` edit from the UI**: the UI would
  have to read, patch and write the whole state JSON, racing the engine's
  own saves, and a bad path would fail the whole state. Rejected.
- **A custom QML editor keyed on plug-in id `org.sonora.tonaltrim`**:
  breaks ADR-0308 and every third-party equivalent. Rejected.
- **Skip the file slot in v1 (Neutral/Warm/Open only)**: ships a working
  editor sooner but leaves the "File" choice unreachable from the UI and the
  Master Assistant source impossible. Rejected as the plan; it stays the
  fallback if F3 slips (F4 hides the File button when `InsertInfo.files` is
  empty).
