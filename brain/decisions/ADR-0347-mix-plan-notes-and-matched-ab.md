# ADR-0347: Mix plan notes under steps, and A/B at matched loudness

Status: Accepted, 2026-11-22. Plan: `planning/plans/ai.mix_space.md`.
Builds on ADR-0307 (Mix Assistant wire) and ADR-0336 (space styles).
Protocol 114 (112 and 113 are reserved by other PRs).

## Summary

Two things the Style selector (ADR-0336, #1199) left out because the wire
had no room for them:

1. `MixPlanStep::notes`: what the planner says under a step ("Track Bass:
   kept dry", "refused (send_too_wet): ..."), carried as `note\t<text>`
   lines after the step's members. A 111 decoder refuses the tag, so this
   moves the protocol to 114.
2. Command `mix.plan.ab` (`api/mix_plan_ab.h`) beside a new capability
   `mix.ab_match`: side B plays the checked members as an audition outside
   History with a monitor trim that matches B's integrated loudness to A's;
   side A is the document, trim 0. The reply carries the side, the trim in
   hundredths of a dB and whether a match was measured.

## Decision

1. **Notes belong to a step.** At most `kMaxMixPlanStepNotes` (16) per
   step, none empty, all after the step's members and before the diff.
   The engine puts each `model::PlanNote` under the first step whose title
   names its subject (a leading "Track " stripped), else under the last
   step, so no note is lost; past the cap the rest are dropped.
2. **A/B is a listening level, not an edit.** The trim never reaches the
   document, a bounce or a loudness target; Apply stays `mix.plan.apply`.
   Any edit ends the audition; a stale revision is refused with
   `kMixPlanStale`.
3. **No guessing.** Without loudness for one side the reply says
   `matched 0` with trim 0, and the interface shows "unmatched". A trim past
   24 dB, a trim on side A or an unmatched trim is refused by the decoder.
4. **Capability-gated.** The engine announces `mix.plan.ab` only with
   `mix.ab_match`, so the contract lands before the audition: an engine
   without it never receives the command, and the interface hides the A/B
   button.

## Consequences

- This PR: the contract, the fake, its tests, and the engine's notes on
  the wire. The engine's audition (monitor trim, matched loudness) and the
  UI (notes under steps, the A/B button) follow in their own slices.
- Text stays locale-free: the trim is an integer.

## Alternatives

- **Notes as a plan-level list**: rejected; the window shows them under
  the step they explain.
- **A/B by applying and undoing**: rejected; it fills History and the
  undo stack with listening, and cannot match loudness.
