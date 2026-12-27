# Plan: native-root - AS Root, a low boost that follows the guitar's note

Status: approved (assigned directly by the coordinator, 2026-12-27)
ADR: ADR-0413 (holds the design). Difficulty L, risk med: one plugin, one window.

1. Goal: pick the DI, Analyze, correct the notes, Apply; the boost of AS Root
   on the guitar then follows them. Out of scope: live following, buses, VST3.
2. Contracts: none. The map is the automation lane of `note` (ADR-0413 §2).
3. Slices, in order, one branch `feat/as-root`:
   | Slice | Files |
   |---|---|
   | processor, suites, presets | `plugins/native/root` |
   | registration, faceplate, help | editor tests, `ui/qt/src/plugin_face_racks_more.cpp`, `docs/plugins` |
   | root tracker for clean DIs | `common/pitch` (`root_line`) |
   | map and lane, Qt-free | `ui/root_notes` |
   | take reader, window | `ui/qt` |
4. Needs a build: compile; `dsp_root`, `native_root`, `pitch_root_line`,
   `ui_root_notes`, `ui_root_take`, `ui_root_window`, `ui_faceplates`; confirm
   or correct the bars; golden files; CPU, then drop `EXPERIMENTAL`.
5. Main quality work: coverage and stability of the detector on the owner's DIs
   (the prototype had a note in about half the frames).
6. Needs ears: a real DI and its distorted track (QA with the owner).
