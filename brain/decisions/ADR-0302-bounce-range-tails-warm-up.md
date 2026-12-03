# ADR-0302: Bounce range, tails and warm-up

- Status: Accepted (contract). The engine slice (range plan, offline and
  real-time warm-up, file-name stamp) and the interface slice (RANGE block of
  Bounce Mix) amend the Status when they land.
- Date: 2026-11-20
- Plan: `planning/plans/ui.bounce_range.md`
- Composes with: ADR-0182 (additive bounce words), ADR-0263 (sources and
  stems), ADR-0301 (missing sources)

## Summary

- The owner's request: bounce only the selected range, as Space plays only it.
- The range is the existing `[start, end)` of `api::BounceOptions`, already
  on the wire and honoured by both modes; end 0 is the end of the last region.
- A tail (effects ringing out) is `end` extended by the interface. The engine
  and the contract need nothing for it.
- Warm-up is one additive word on `mix.bounce`: `preroll=<frames>`. No
  protocol bump, by the precedent of `file=opus|ogg` (ADR-0182 section 4).
  The engine advertises `mix.bounce.range` in `Hello::capabilities` when it
  honours the word; an engine without it refuses the word by name, and the
  interface sends it only under the capability.
- File naming by range; a range file equals the same range cut from the
  whole-session bounce within the warm-up rules below.

## Decision

1. `preroll` is a count of frames rendered before `start` and never written
   to the file. It is clamped at frame 0 (a preroll larger than `start`
   starts at 0). Absent or 0 is the old behaviour, and `format_bounce_argument`
   leaves the word out at 0, so the argument of a default `BounceOptions` is
   byte-identical to the one before this ADR.
2. Offline: the private session starts at `start - preroll`; blocks before
   `start` are rendered and dropped; progress counts only the kept part. The
   BWF `time_reference` stays `start`. Offline runs no inserts (ADR-0263
   section 12), so its warm-up only settles automation, sends and the reader;
   the bytes are those of preroll 0.
3. Real time: the engine locates to `start - preroll`, rolls, and arms the
   master tap when the transport crosses `start`. The audio thread only
   compares the position with an atomic and flips a flag: no lock, allocation
   or I/O.
4. Equality rule: the file of `[a, b)` is frames `[a, b)` of the whole-session
   file, sample-exact offline. In real time it matches within the warm-up:
   state that needs more history than the warm-up (a reverb that had rung
   for longer than it) differs, and that is the documented limit, not a bug.
   The interface default is a 2 s warm-up and a 3 s tail.
5. Naming: with no name given and a range other than the whole session, the
   file is `<session> Bounce <S>-<E>` (stems `<track> <S>-<E>`), S and E in
   the file-safe `00m12s300` form, never with a colon. The whole session
   keeps the old name.
6. Until the engine slice lands, the engine neither announces
   `mix.bounce.range` nor accepts a non-zero `preroll`: it refuses it with
   the unknown-word reason, as an older engine does.

## Consequences

- The fake engine's default capabilities stand for today's engine and
  leave `mix.bounce.range` out, so it refuses `preroll` by name (the engine
  conformance test compares the two lists); configured with the capability it
  accepts and records the word (`FakeEngine::last_bounce()`).
- Missing sources (ADR-0301) refuse a bounce only for clips overlapping
  `[start - preroll, end)`; that check belongs to the engine slice.

## Update: the interface slice (RANGE block of Bounce Mix)

- `BounceRangeBlock.qml` chooses Whole session, Selection (the Edit
  selection), Loop range or Custom (two times typed in the main counter's
  format); the plan is `ui/qt/src/bounce_range.*`, pure, asked of the session
  through `SessionModel::bounceRange`. Selection and Loop are greyed with "No
  selection" / "No loop range"; the dialog opens on Selection when the Edit
  selection is a range, else on Whole session, and resets that on every open.
- The tail is `end` extended by the length field (3 s). Deviation from the
  plan's "on by default": for the whole session it follows the range and is
  off, because end 0 already means "to the last region" and the argument of a
  plain bounce stays what it was; it is on for a part of the session, and the
  button turns it on for the whole one too.
- The warm-up (2 s) is sent only when the engine announces
  `mix.bounce.range`; the row is hidden otherwise. An empty or invalid range
  keeps OK off and the reason is written in the dialog; the engine's sentence
  for an empty range is kept word for word.
- The name stamp shown is computed from the start and end as sent (tail
  included), in `00m12s300` form; the engine writes the file name.

## Amendment (2026-12-03): the range from a marker

The RANGE block gains a fifth choice, **Marker**, with a picker listing the
session's markers in timeline order (`ui/qt/src/bounce_range_markers.{h,cpp}`,
pure and Qt-free like `bounce_range.h`).

- A range marker (length > 0) gives `[position, position + length)`.
- A point marker gives `[position, next)`, where `next` is the first marker
  that starts after it (twins at the same position are skipped), or the
  session's end for the last one.
- The window opens on Marker when a range marker is named `bounce` (any
  case): the owner keeps one per session for the mix he delivers. Otherwise
  the default is unchanged (Selection with a range, else Whole session). As
  with the other choices, nothing carries over to the next opening.
- Refused in the block before OK, never sent: no markers ("No markers", the
  button greyed), a marker that is gone, or a marker that starts at or past
  the session's end. A range marker may end past the last region; the file
  then holds silence there, as a long selection does.
- The tail and the warm-up follow the range as for any part of the session;
  the plan is the same one Offline, Real time and a Tracks or bus source
  send. No wire change: the engine still receives `start=`, `end=`.
