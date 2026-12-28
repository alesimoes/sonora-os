# Plan: plugins.rotary - AS Rotary (short)

Status: approved by the coordinator's assignment (2026-12-27); ADR-0414.

1. Goal: a rotating-speaker insert (slow, fast, brake) for organ, guitar, vocals.
2. Design: 3U walnut rack faceplate from the shared rack parts.
3. Contracts: N/A - no engine, wire or format change.
4. DAW core: N/A.
5. DSP: `plugins/native/rotary/` (ADR-0414 sections 1 to 5); class A.
6. UI: rack table entry, group, control help, help page, screenshot scene.
7. Tests: `dsp_rotary`, `native_rotary`, the existing faceplate, help, preset
   and latency tests.
8. QA: change speed while playing; sum to mono.
9. Open: build, goldens, CPU bench; install only after (EXPERIMENTAL).
10-13. As `.claude/rules/`; one slice (dsp-engineer, S/med), branch feat/as-rotary.
