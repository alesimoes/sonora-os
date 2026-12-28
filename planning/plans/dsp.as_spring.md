# Plan: dsp.as_spring - AS Spring spring reverb

Status: approved (coordinator's task, 2026-12-27; written by the implementer)

## 1. Goal
A studio and amp spring reverb as a native plug-in, ADR-0412. Out of scope:
AS Echo's spring, the high chirp path, added reflections.

## 2. Design
Rack faceplate, brown grain, 3 units (`plugin_face_racks.cpp`).

## 3. Contracts
N/A - no wire, session or protocol change.

## 4. DAW core
N/A.

## 5. Plugin and DSP
`plugins/native/spring/`, presets, help, catalog lists. CPU class C (target).

## 6. UI
Face table, help words, group, screenshot scene.

## 7. Tests
`dsp_spring`, `native_spring`, `native_factory_presets`,
`native_default_latency`, UI face and group tests.

## 8. QA
Guitar and snare through both tanks; mono fold; automate every knob.

## 9. Quality checks
code-reviewer, rt-safety-auditor, CPU bench, golden render.

## 10. Code standards
`.claude/rules/code-structure.md`.

## 11. Slices
One slice, dsp-engineer, M, med.

## 12. Open
| Question | Recommended default |
|---|---|
| Install before the bench? | No (EXPERIMENTAL) |

## 13. Done =
- [ ] built, tests run
- [ ] golden files rendered, CPU measured, EXPERIMENTAL removed
