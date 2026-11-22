# ADR-0349: `mix.refx.register`, a reference style's numbers on the wire

- Status: Accepted (contract), 2026-11-22.
- Plan: `planning/plans/ai.reference_fx_analysis.md` §3.2-3.3, §11 (S4, PR-2).
- Amends: ADR-0346 (who fills `RefStyleStore`), ADR-0307 (one more
  command under `mix.assist`).
- Protocol: 116 (112 to 115 are reserved by open contracts).

## Summary

ADR-0346 put reference styles (`refx:<tag>`) in the engine's
`RefStyleStore` but left open how a tool outside the engine fills it. This
ADR adds one control command, `mix.refx.register`, whose argument is the
tag and seven numbers in physical units. The interface's reference panel
and the mix agent's `analyze.reference_fx` both use it; neither sends the
report, the reference's audio or its path.

## Decision

1. Command `mix.refx.register` (`contracts/api/include/sonora/api/refx_style.h`),
   in the catalogue as an Engine command taking an argument, announced only
   beside `mix.assist`. Argument:
   `tag=<tag>;decay_s=;predelay_ms=;size=;low_cut_hz=;high_cut_hz=;width=;wet_db=`,
   numbers written `%.17g` with a `.` whatever the process locale. Every key
   exactly once; an unknown key (`path`, `audio`, ...) is refused, so the
   wire cannot grow a path by accident.
2. The decoder checks shape and finiteness only. The engine's
   `RefStyleStore::put` checks Sonora Reverb's ranges and refuses, never
   clamps (ADR-0346 §2). The kind comes from the decay (ADR-0346 §3).
3. Ok's message is `refx:<tag> <kind>` (`big space`, `plate`, `other`).
   A known tag is replaced. The store empties when a session opens.
4. The mix agent runs it through `agent.command` with the tool equal to the
   command id (ADR-0341 §4). It is excluded from the generated tools
   (`engine_only`, `coverage.json`): `analyze.reference_fx` is the tool, and
   it registers the style after its analysis. It is harmless (it writes no
   session state and nothing on disk), so it is not held for approval.
5. The report-to-numbers conversion is the caller's: the reverb step of the
   report's `chain` (`decay` s, `predelay` ms, `size` %, `low_cut`,
   `high_cut` Hz, `width` %, `mix` % as `20 log10(mix/100)` dB), preferring
   the vocal's, then the drums', then the first. A missing parameter
   refuses the registration; nothing is filled in.

## Consequences

- One protocol bump for a command that a 111 engine would answer
  `UnknownCommand`; the Hello refusal makes that case impossible.
- The analyser never talks to the engine: `sonora-analyze` stays offline,
  and what reaches the engine is seven numbers the operator or the agent
  chose to send.

## Not in this decision

Per-role returns and the delay recipe (later ADR-0346 slices), the
`owner_reference` preset export, the interface panel itself (S5).
