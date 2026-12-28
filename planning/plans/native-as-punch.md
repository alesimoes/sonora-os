# native.as-punch: AS Punch compressor

Owner-assigned through the coordinator (2026-12-27). Grade: M, med (one
plug-in). Decisions: ADR-0409. No new contract.

## Slices (one engineer, dsp)

1. DSP, descriptor, response, presets, suite, registration: `plugins/native/punch`.
2. Faceplate (rack table, black, GR meter), scene, help page and drawing.
3. ADR, this plan, docs/plugins/as-punch.md.

## Open (default: stay EXPERIMENTAL)

- Build and run `native_punch`, `native_factory_presets`,
  `native_default_latency`, `ui_faceplates`, `ui_plugin_help`.
- Generate `tests/golden/`; bench CPU; then drop EXPERIMENTAL.
