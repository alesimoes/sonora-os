# Plan: plugins.stepped_eq - AS Stepped EQ

Status: approved (assigned by the coordinator, 2026-12-27)
Written by: dsp-engineer   Dispatched by: coordinator   Architect sign-off: N/A - one plugin, no contract

## 1. Goal and user experience
An insert, AS Stepped EQ: four bands on switched frequencies with a Q that
narrows with gain, a Q switch on low and high.
## 2. Design
Rack faceplate from a table (ADR-0408 section 5).
## 3. Contracts and integrations
N/A - the existing Processor interface. ADR-0408.
## 4. DAW core
N/A - no engine change.
## 5. Plugins, DSP, host
`plugins/native/stepped_eq`, CPU class A, EXPERIMENTAL until benched.
## 6. UI
Faceplate table, scene, help page and tooltips.
## 7. Tests
`native_stepped_eq` (quality suite), `native_response_match`,
`native_default_latency`, `native_factory_presets`, `ui_faceplates`,
`ui_plugin_help`, `ui_face_help`, `ui_plugin_groups`.
## 8. QA
Insert, turn every switch while playing, check no words overlap.
## 9. Quality checks
code-reviewer, rt-safety-auditor (new process path); CPU bench; goldens.
## 10. Code standards
`.claude/rules/code-structure.md`, `design-faceplates.md`.
## 11. Dependencies and order
One slice: dsp-engineer, M, risk med, sonnet, branch feat/as-stepped-eq from
integration/2026-12-27.
## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Exact frequency sets | ours, as ADR-0408 section 1 |
| Stepped gain | continuous |
## 13. Done =
- [ ] suites pass, goldens generated, CPU in class A, EXPERIMENTAL removed
