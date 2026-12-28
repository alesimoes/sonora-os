# Plan: plugins.vocal_rider - AS Vocal Rider

Status: approved (assigned by the coordinator, 2026-12-27; write only)
Design: ADR-0416.

## 1. Goal and user experience
An automatic fader on a vocal track: target, range, slow or fast, idle level.
Out of scope: writing automation, music side chain, look-ahead.

## 2. Design
Rack faceplate (3U) with the knobs on the left and a moving fader on the right.

## 3. Contracts and integrations
N/A - none changed. ADR-0416.

## 4. DAW core
N/A - no engine change.

## 5. Plugins, DSP, host
`plugins/native/vocal_rider/`, class A, EXPERIMENTAL until benched.

## 6. UI
`more_racks()` entry, `FaceRiderFader.qml`, help words, screenshot scene.

## 7. Tests
`dsp_vocal_rider`, `native_vocal_rider`; faceplate, groups, help, preset and
latency tables updated.

## 8. QA
Open: listen on a real vocal; `mix-face-vocal-rider` scene for text overlap.

## 9. Quality checks
Open: build, code-reviewer, rt-safety-auditor, CPU, golden files.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`.

## 11. Dependencies and order
One slice (dsp-engineer), difficulty M, risk low.
