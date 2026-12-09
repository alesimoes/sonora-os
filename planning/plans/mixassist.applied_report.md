# Plan: mixassist.applied_report - say where Apply put every change

Status: approved
Written by: ui-engineer (owner request, 2026-12-09)   Dispatched by: coordinator

Problem: after Apply (one undo step) the window clears the plan and shows one
line, "Applied 2 steps. Undo: ...". The operator cannot tell which track got
which insert slot, which bus was created, which fader moved and by how much.

## 1. Goal and user experience
An "APPLIED" list stays in the Mix Assistant window after Apply, until the next
Suggest or a new session: "Track Vox: fader -3.2 dB (from 0.0 dB)", "Track Vox:
insert slot B = Compressor (before EQ)", "Bus Guitars created", "Routed to Bus
Guitars: A, B, C". Each line about a track has Select (the mixer's own
selection); "Copy report" puts the lines on the clipboard.
Out of scope (follow-up): flashing the changed strips in the mixer for a few
seconds. It needs a "recently changed strips" signal on `SessionModel` and the
strip QML; no contract is needed on the wire, but it is not this PR's files.

## 2. Design
Reuses the window's rows and buttons; no new component.

## 3. Contracts and integrations
None. Built in the interface from the checked members (op_codec bytes) and the
session snapshot the window already holds (`Hooks::snapshot`), the same walk
`step_diff.cpp` uses for the preview. No wire, format or protocol change; no ADR.

## 4. DAW core
N/A: the engine is not touched.

## 5. Plugins, DSP, host
N/A.

## 6. UI
`ui/qt/mix_assistant/applied_report.{h,cpp}` (pure, no Qt): operation -> line.
`MixAssistantModel`: `appliedLines`, `appliedText`; the report is computed at
Apply against the session as it was, and shown only when the engine answers Ok
(a refusal leaves no report of changes that did not happen).
`MixAssistantWindow.qml`: the APPLIED group; `Main.qml` passes `session`.

## 7. Tests
`ui/qt/tests/test_applied_report.cpp` (fader, pan, bus fader, send level, new
bus + send + insert + routes, insert neighbours, unreadable members) and the
Apply test of `test_mix_assistant.cpp` (report kept, cleared by Suggest).

## 8. QA
Run All, Apply, read the list, press Select on a line, Copy report, Suggest
again: list gone.
