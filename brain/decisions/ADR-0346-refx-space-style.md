# ADR-0346: Reference styles (`refx:<tag>`) on the space planner

Status: Accepted, 2026-11-22. Plan: `planning/plans/ai.reference_fx_analysis.md`
section 11, slice S4. Amends ADR-0336 (the style suffix of `mix.plan.propose`);
builds on ADR-0339 (`sonora.refx/1`) and ADR-0335 (`validate_space`).

## Summary

A space style may now be `refx:<tag>`: numbers measured from an owner's
reference mix, registered in the engine for the session, then planned like a
library style. The wire gains only the id alphabet; no new field, no protocol
bump. The tag is 1 to 27 lower-case letters, digits or `_`, so it cannot spell
a path or a file name; no audio or path is held anywhere.

## Decision

1. `api::decode_mix_plan_request` accepts `;style=refx:<tag>` in addition to
   the library ids of ADR-0336 (`api::is_refx_style_id`). Same scope rule: only
   `which=space` and `which=all`.
2. The engine holds the numbers: `RefStyleStore` (`engine/control`), filled by a
   tool through `MixAssistService::ref_styles()`. `put` refuses a bad tag, a
   non-finite value or one outside Sonora Reverb's ranges; it never clamps.
   `reset()` (a session opened) empties it.
3. The style's kind comes from the measured decay (>= 2.0 s Big Space, >= 1.2 s
   Plate, else Other), never from the report, so a measured tail cannot send
   bass or kick into a hall. `validate_space` limits apply unchanged.
4. An unregistered `refx:` id is refused like an unknown library id.

## Not in this slice

Per-role returns and the delay recipe from the report, the report-to-style
conversion in `sonora-analyze`, the ssp tool that registers a style
(`analyze.reference_fx`, PR-2) and the `owner_reference` preset export.
