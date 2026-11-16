# ADR-0251: The pitch.edit command and the pitched-region enable (no protocol change)

Status: Accepted (2026-11-15; architect decisions delegated by the owner 2026-11-14)

## Summary
"Edit pitch..." in the Edit window's playlist menu becomes the registry command
`pitch.edit` (Interface domain, no argument, no wire message). It is enabled only
when the selected region's audio is pitched, single-voice material; a greyed entry
says why on a line under it. No key is bound in `protools.json` or `logic.json`.

## Context
ADR-0143 gave the panel; #858 reached it from the menu with a private `pitch`
command and `hasRegion()` as the whole enable rule, so drums or a chord opened a
panel whose only content was a refusal.

## Decision
- `pitch.edit` is in `contracts/api/include/sonora/command.h`, `CommandDomain::Interface`:
  the window runs it, the engine never sees it. A table row is not a wire change:
  protocol stays 78, session and window formats are unchanged.
- The handler is installed by `attach_pitch_panel` and is the menu's own path, so
  the menu, a profile that binds it and the command palette behave the same. It
  fails with the disabled reason when no pitched region is selected.
- Enabled = the engine advertises pitch edit, a region is selected, and
  `PitchEditorModel::analyse` accepts its audio. Unpitched and polyphonic audio are
  refused by the model, whose reason is the one shown. A region whose audio cannot
  be read stays offered: opening the panel then shows that refusal as a held notice.
- The verdict is cached per region identity (id, position, length, source offset,
  source), so opening the menu does not read audio again; an edit that changes the
  region changes the key and the next question analyses afresh. The analysis runs on
  the interface thread, never the audio thread.
- No default key. There is no published binding to cite (ADR-0004); a profile may
  bind `pitch.edit` and a misspelt id still fails to load.

## Consequences
One extra analysis per newly selected region when the menu opens. ADR-0143's
amendment of 2026-11-15 is refined by this rule.
