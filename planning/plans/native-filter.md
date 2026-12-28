# Plan: native-filter - AS Filter, ladder filter with envelope

Status: draft (written by dsp-engineer with the slice; no architect sign-off)

1. Goal: a creative resonant low-pass insert (research 2026-12-27 section 8).
2. Design: rack faceplate, two units, black and cream, fluted knobs; drawn from
   the shared parts (`plugin_face_racks_more.cpp`).
3. Contracts: N/A - no protocol or session change. ADR-0415.
4. DAW core: N/A.
5. DSP: `plugins/native/filter` (ADR-0415), class B, EXPERIMENTAL until benched.
6. UI: faceplate, help page and circuit, tooltips, screenshot scene.
7. Tests: `native_filter`, `native_factory_presets`, `native_default_latency`,
   `ui_faceplates`, `ui_plugin_help`, `ui_face_help`, `ui_plugin_groups`.
8. QA: insert it on a synth and a drum loop; sweep cutoff at full resonance.
9. Quality: RT audit of `process`; code review.
10. Code standards: `.claude/rules/`.
11. One slice: dsp-engineer, M, med.
12. Open: goldens and CPU on the bench; then drop EXPERIMENTAL.
13. Done: tests of section 7 pass; CPU inside class B.
