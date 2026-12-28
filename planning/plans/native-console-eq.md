# Plan: native.console_eq - AS Console EQ

Status: implemented, unbuilt (design: `planning/plans/native-console-channel.md`
on `design/console-eq-channel`; decisions: ADR-0405). Difficulty M, risk med.

## Slices (one branch, `feat/as-console-eq`)
1. Shared faceplate parts and per-unit design size.
2. Processor, suite, quality bars, presets, bundle (`EXPERIMENTAL`).
3. Faceplate, response drawer, UI test with the no-overlap rule.
4. Lists (CPU class, descriptions, groups, help, docs).

## Left
- Build and run the suites; generate the golden files; measure CPU (class B),
  then drop `EXPERIMENTAL`.
- Modern colours of the faceplate (design section 5); the compact view uses them.
- The faceplate text test with a forced DejaVu Sans pass and both themes (the
  application has one theme today).
