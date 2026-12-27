# Plan: dsp.as_air - AS Air, fixed-band EQ with an ultra-high shelf

Status: approved by the coordinator's assignment (2026-12-27); short plan.
Grade: M, risk med (one plugin). ADR-0410.

## 1. Goal
Insert AS Air; six fixed bands, a Q law switch per end, hardware-like panel.
## 2. Design
Rack faceplate (FaceplateRack), midnight blue, 3U; a Q knob only on Manual.
## 3. Contracts
N/A - no wire or session change; new processor id `org.sonora.air`.
## 4. DAW core
N/A.
## 5. DSP
`plugins/native/air`, class A, zero latency. EXPERIMENTAL until benched.
## 6. UI
Faceplate table, help, control words, screenshot scene.
## 7. Tests
`native_air` (suite), editor tests (response, presets, latency), UI tests
(faceplates, help, groups, words).
## 8-9. QA and checks
Open: nothing built or run; goldens, CPU, overlap test, code-reviewer and
rt-safety-auditor.
## 10-11.
One branch, `feat/as-air`, from `integration/2026-12-27`.
