# ADR-0336: Space styles on mix.plan.propose, and how Claude chooses one

Status: Accepted, 2026-11-21. Plan: `planning/plans/ai.mix_space.md` (PR C).
Builds on ADR-0335 (the ambience contract), ADR-0307 (Mix Assistant wire),
ADR-0332 (Claude local engine), ADR-0337/0338 (agent protocol and policy).

## Summary

The Mix Assistant's space planner (`AmbiencePlanner`,
`engine/control/include/sonora/mix_space_plan.h`) takes a **style**: one of
the five library ids (`tight_room`, `slap_and_echo`, `warm_plate`,
`wide_hall`, `dark_chamber`; our own names) or Auto. The style travels as an
optional suffix of the existing `mix.plan.propose` argument,
`which=space;style=wide_hall`, decoded by `api::decode_mix_plan_request`.
No protocol bump. An unknown id is refused with a reason before any planner
runs. Claude does not get new one-shot reply ops (`kReplyOps` stays at
four): its choice of style reaches the session only as this argument, so
every value it implies passes `validate_space` in the engine.

## Decision

1. **Wire.** `decode_mix_plan_request` accepts what `decode_mix_plan_scope`
   accepts plus `;style=<id>`, the id being 1 to 32 lower-case letters or
   `_`. `decode_mix_plan_scope` is unchanged. An older engine refuses the
   suffix with its scope error, which the window shows; nothing is applied.
2. **The style is checked against the library, never guessed.**
   `MixAssistService::propose` refuses an id `LibrarySpaceStyles` does not
   hold ("space style ... is not in the library"), before scope All could
   turn the planner's refusal into a note.
3. **What a style sets.** Guitar Space, Keys Space, Drum Big Space and Vocal
   Double take the chosen style; the Drum Plate stays a plate unless the
   chosen style is one. Auto gives each return its role default (Warm
   Plate, Wide Hall, Warm Plate, Wide Hall, Slap and Echo).
4. **Hard limits refuse, never clamp.** The planner builds the
   `SpaceProposal`, runs `validate_space` and drops what breaks a rule: the
   whole return for a per-return rule, the source's last send for the
   per-source sum. Each drop is a plan note naming the rule
   (`refused (send_too_wet): ...`). Bass and kick are never proposed to a
   Plate or Big Space; the existing Drum Room, which the kick feeds, now
   cuts at 250 Hz.
5. **Claude ops.** The plan's `choose_space_style` and `set_space_param`
   reply ops are not added. The one-shot reply parser lives in `assistant/`,
   which may not link `engine/control` (ADR-0007 DAG), so it could not run
   `validate_space`; a copy of the limits there would drift. ADR-0337 makes
   the agent's route `plan.propose(space)`: the style key on that tool's
   schema is the follow-up that lets Claude choose, and it lands on the
   argument of decision 1.

## Consequences

- Everything stays a proposal: AddBus, AddSend and AddInsert steps applied
  as one undo by the existing path (ADR-0252). Nothing on the audio thread.
- The UI's Style drop-down (plan section 2/6) sends the suffix; it is the
  ui-engineer's slice.
- The style library is a table in code until it moves to the
  `sonora.preset/1` factory tier (ADR-0330); the ids are the contract.

## Alternatives

- **Grow `kReplyOps`** with clamped values: rejected; ADR-0338 refuses out
  of range values rather than clamping, and the limits are the engine's.
- **A new command for the style**: rejected; the scope argument already
  carries the request and the window sends one command.
