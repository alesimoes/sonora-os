# ADR-0295: Key sequences in the key map, memory-location recall and clip-boundary navigation commands

Status: Accepted (2026-11-18; plan planning/plans/ui.editing.navigation_keys.md, merged in #999)

No protocol (102), session format or window format change.

## Summary
Three Interface-domain commands join the catalog: `marker.recall` (takes the
1-based location number as decimal text), `edit.cursor_next_clip_boundary`
and `edit.cursor_prev_clip_boundary`. A key map key may be a chord sequence
with at most one `<digits>` placeholder, so Pro Tools' keypad recall
(". 1 2 .") is data: `"numpad_period <digits> numpad_period"`. The neutral
`SequenceMatcher` (`ui/keymap/include/sonora/key_sequence.h`) matches them
with no clock and no toolkit type.

## Context
Pro Tools recalls memory location N with keypad Period, N, Period, and moves
the insertion point to the next / previous clip boundary with Tab /
Ctrl+Tab. The key map bound one chord to one command; there was no way to
write a multi-key binding or to hand typed digits to a command.

## Decision
1. Commands (`contracts/api/include/sonora/command.h`), all
   `CommandDomain::Interface`: the recall goes through the interface's
   existing locator exactly as a click on a Memory Locations row does, and
   moving the insertion point is not an edit (nothing saved, nothing undone).
   Interface commands never cross the engine wire (the engine installs and
   advertises Engine commands only), so the protocol stays at 102.
   `contracts/api/tests/test_wire.cpp` lists the three ids as Interface.
2. The number is the row in the Memory Locations window's "#" column (list
   order). Adding a location can renumber later ones; stable numbers need a
   `Marker` field and a format change, a separate item.
3. Grammar: a key holding a space is a sequence; chords are separated by
   exactly one space; at least two steps. `<digits>` captures one or more of
   `numpad_0`..`numpad_9` (no modifier) as typed and is the command's
   argument: the command must take an argument and the binding must not give
   one. A sequence of fixed chords is allowed.
4. Load errors (file, line, key, reason; nothing applied): a single-chord
   binding equal to a sequence's first chord; two identical sequences; one
   sequence a prefix of another; `<digits>` first (digits alone stay
   ordinary keys), last (nothing would end it), twice, or followed by a
   keypad digit (the placeholder would take it).
5. Sequences live in `KeyMap::sequences()`, apart from `bindings()`, so the
   reachability, footer and coverage code that reasons about single chords
   never mistakes a sequence for one. `KeyMap::resolve(KeyChord)` is
   unchanged.
6. Matcher: the router feeds each chord before `resolve`. `NotStarted`
   (resolve as usual), `Pending` (consumed), `Matched` (binding + argument),
   `Cancelled` (Escape is swallowed; any other chord is replayed as an
   ordinary key, resolved and not fed again). A chord that ends an open
   sequence is first fed again, because it may begin another
   (`Result::abandoned`): ". ." therefore opens a new recall. No timeout, so
   the router keeps the pending text on the status line for as long as a
   sequence is open. In the conflict check `<digits>` overlaps a literal
   keypad-digit step (same sequence, or one a prefix of the other). The TUI
   keeps its own KeyMap and does not use KeyRouter, so it gets no sequences
   here (follow-up `ui.tui.key_sequences`).
7. Fake: `ui/keymap/include/sonora/key_sequence_fake.h` installs recording
   no-op handlers for the three commands, until the UI slices implement them.

## Alternatives rejected
- A `sequence` member holding an array of chords: more JSON for the same
  meaning, and a second way to write a key.
- A modal "recall mode" key: needs its own mode indicator and is not the
  workflow the engineer has in their hands.
- A timeout to end a sequence: wall clock in the input path, flaky tests, and
  Pro Tools has none.
- Stored numbers on `Marker` now: a format change the workflow does not need
  yet.

## Consequences
- The interface's key router owns one `SequenceMatcher` per loaded map and
  shows `pending_digits()` while a sequence is open (slice U1).
- Tab to Transients is not decided here; it needs a transient-detection spec.
