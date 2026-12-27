# ADR-0398 — Pitch editor: notes move in time, proposals before alignment, listening before Apply

- Status: **Proposed**, 2026-12-27.
- Proposed by: ui-engineer, from the owner's request (2026-12-27): commands of
  the vocal pitch editor stay disabled; tune the voice, shape the vibrato and
  put the voice in time with the music, naturally.
- Builds on: ADR-0360 (the editor, its render and sidecar), ADR-0260 (the
  engine's preview voice), ADR-0247 (session key).
- Amends: ADR-0360 section 3 (added vibrato), section 5 (grammar, limits) and
  "Apply is the audition".

## Summary

- 1: every control acts or is not there. With no note selected an edit reaches
  every note.
- 2: a note carries two optional numbers, how far its start and end are heard
  from where they were sung. New capability `pitch.tune.time`; an engine
  without it is never sent a move. No protocol bump, no session change.
- 3: the time change is one time-domain pass (WSOLA) over the tuned audio,
  along one piecewise-linear map. Where nothing moves the samples are the
  same ones.
- 4: alignment is **proposed**, note by note, to the tempo grid or to another
  track's onsets. Nothing moves until it is accepted; each note can be refused;
  an amount in percent says how far.
- 5: Listen plays the edited phrase, or the same notes as sung, before Apply.
- 6: unproven until built and heard; see the end.

## Context

The inventory is `planning/reviews/2026-12-27-pitch-editor.md`. In short:
eleven controls were greyed until a note was selected, four more until
"Add vibrato" was on; an engine that went away during a render left the whole
editor disabled; there was no way to move a note in time; and the only way to
hear an edit was to apply it.

## Decision

### 1. Controls

An edit's targets are the selected notes, or all when none is selected; the
readout says "All notes". Rate, Depth, Delay and Attack switch the new vibrato
on when first turned. Where the singer had a vibrato, the new one starts at its
rate and depth and replaces it (`vibrato_pct` 0), so the rate of a sung vibrato
can be changed. A refusal is a held notice, not a dead button. A tuned region
opened again can be reset and applied: one untouched note is sent, which
renders the take's own samples.

### 2. Wire

`n=` takes two more fields, `MSTART:MEND`, frames, after the vibrato's four.
Notes that touch keep touching. A note at the region's own edge cannot move
that edge: there is no audio past it. A move is at most 1,920,000 frames, a
stretch at most 4 times (the editor stops at 3, and warns past 1.5). The list
grows from 512 to 1500 notes and from 48 to 60 KiB, because a whole take goes
in one list and a long vocal has more than 512 notes.

### 3. Render

`common/pitch`: `time_map` turns the list into anchors (sung frame, heard
frame), and `warp_time` follows them after the pitch pass. Every listed note is
held in its place; the gap between two notes takes up the change. The 80 ms
before a note's start and the 40 ms after its end are carried rigid, so
consonants are not stretched. A quiet step jumps to its exact place, so an
error never adds up. The region's length never changes and the take is never
written.

### 4. Alignment

`find_onsets` finds where another track's notes begin (level rise over the
30 ms before). A note's target is the nearest place within 150 ms; two notes
never get one place, the nearer has it; less than 5 ms off is left. Accepting
is one undo step. Notes that do not all fit go as far as their neighbours
allow, and the status says how many fell short. TIMING on a note keeps
0 to 100 % of its move.

### 5. Listening

`render_phrase` renders the selected notes, or what the roll shows (30 s at
most), off the interface's thread with the engine's own shifter and warp. It is
written to a temporary file and played by the preview voice (`loop.preview`).
The session is not touched.

## Alternatives rejected

- **Aligning on one press.** The owner: never blindly. A singer's phrasing is
  often off the grid on purpose.
- **A phase vocoder.** It smears consonants; a solo voice is one period at a
  time, which is what a time-domain splice copies.
- **Cutting the region at each note** and moving the pieces. It leaves holes
  and overlaps, and the edit list could no longer be opened again.

## Unverified

- No part of this was compiled or run by its author: the C++, the QML and their
  tests are written, not built.
- The warp was measured as a Python prototype on synthetic voices (98 to
  700 Hz, five moves): onsets within 4.4 ms, level within about 0.1 dB,
  untouched audio identical. No real singing was heard through it.
- `find_onsets` is meant for drums and plucked or struck parts. Legato
  strings or a pad give few onsets or none.
