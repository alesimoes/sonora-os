# ADR-0366: A Mix Assistant apply is always one undo step

Status: Accepted (rt-engineer, 2026-12-10; plan `planning/plans/mixassist.fader_undo.md`).

## Summary

`model::is_undoable()` treats a non-empty Compound labelled
`kMixAssistStepLabel` ("Mix Assistant") as undoable even when every member
is a mix value (SetMix, SetSendMix, SetBusMix). History pushes a step whose
edit is the one before it, as the engine and every replica already do for
any compound, so Edit > Undo reads "Undo Mix Assistant" after an apply of
faders alone. The engine's `MixAssistReceipt` still restores the values on
Undo and now also keeps the values the apply set, so the Redo right after
sets them again. No contract, wire or file format changes: the label is
already on the wire.

## Context

ADR-0009 §3 keeps mix values out of edit undo. A plan of faders only
therefore made no step: the engine restored the faders through its receipt,
but the interface's Edit menu reads the replica's History, which had no step
to show. With an empty history Undo was dark; with older steps it said
"Undo <older edit>" and clicking it ran the Mix Assistant's undo.

## Decision

1. The label is the marker. Only the Mix Assistant's apply carries it; its
   restore and reapply compounds are labelled "Undo Mix Assistant" and
   "Redo Mix Assistant" so they never make steps of their own.
2. Undo: the step goes, then the receipt's restore values (two updates,
   in revision order, as before). Redo: the step comes back, then the
   receipt's reapply values.
3. The receipt names its step (the revision History recorded for it) and
   holds while the document's values are the ones the apply, its undo or
   its redo left. Undo and Redo of other steps carry it along: they never
   touch values. Any other change, a fader moved by hand or a track
   deleted included, voids it: Undo and Redo then move the step alone and
   leave every value as the user set it. The step's label stays "Mix
   Assistant"; it no longer moves faders. Undo never overwrites a move the
   user made after the apply.
4. Whether the apply pushed a step comes from `is_undoable()`, never from
   `undo_depth()` growing: a push that evicts the oldest step to fit the
   budget leaves the depth where it was (model test
   `test_mix_assist_step_at_budget_edge`).
5. Model-level `accept_plan`/`undo_plan` (plan.h) follow the same rule
   through `is_undoable()`: a "Mix Assistant" plan of values pushes a step,
   which `undo_plan` pops before restoring.

## Consequences

- Undo History lists "Mix Assistant" for every apply.
- After a hand move, the "Mix Assistant" step is an edit no-op. Tests:
  `engine/control/tests/test_mix_assist_commands.cpp`
  (`faders_only_apply_is_one_undo_step`, `hand_moved_fader_is_left_alone`),
  `ui/qt/tests/test_undo_history.cpp` (`test_mix_assistant_faders_only`).
