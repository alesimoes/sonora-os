# Plan: plugins.micro_pitch - AS Micro Pitch

Status: draft (short plan; no architect sign-off)
Written by: dsp-engineer   Dispatched by: coordinator

1. Goal: width for vocals and guitars from a dual detune that does not cancel
   in mono (research 2026-12-27-reference-gear-per-plugin, section 8).
2. Design: 3U rack faceplate, midnight blue (`plugin_face_racks_more.cpp`).
3. Contracts: ADR-0407; parameter ids in `sonora/native/micro_pitch.h`.
4. DAW core: N/A - no engine change.
5. DSP: `plugins/native/micro_pitch`, class B, EXPERIMENTAL.
6. UI: faceplate table, help page, circuit drawing, presets. No new QML.
7. Tests: `dsp_micro_pitch`, `native_micro_pitch`, the cross-processor tables.
8. QA: insert on a vocal and a distorted guitar, check in mono.
9. Quality: unverified until built - tests, RTSan, CPU bench, golden files
   (`SONORA_REGEN_GOLDEN=1` or `--regen-golden`), faceplate overlap test.
10. Standards: `.claude/rules/code-structure.md`, `testing-and-flakes.md`.
11. Order: one slice, one branch `feat/as-micro-pitch`.
12. Open: install by default? Default: no, until benched.
13. Done = tests green, goldens committed, CPU inside class B, EXPERIMENTAL
    removed.
