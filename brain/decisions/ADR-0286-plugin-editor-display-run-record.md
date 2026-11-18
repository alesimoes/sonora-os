# ADR-0286: Recording the display run of plug-in editor windows

Status: accepted. Date: 2026-11-17.

## Summary

The plug-in editor path (ADR-0088, ADR-0012 amendment of 2026-11-03, and the
wire that carries `OpenEditor`) is engineered and merged. What is left is a run under a real display
(WSLg or labwc) with a real VST3 plug-in, which needs hardware and an operator
at a screen. This ADR decides no new design. It records that the run is done
against the checklist in `docs/qa/plugin-editor-display-run.md`, what is
recorded for each scenario, and where the results go. Until a run is recorded
in that file, the editor item stays open for its display part.

## Context

ADR-0088 fixed the behaviour the run checks: one editor per insert, a second
open raises the existing window, `Closed`/`Opening`/`Open`/`Failed` states with
the host's reason, parentless toplevels under WSLg, and the window living and
dying with the host. The host answers `OpenEditor` with `EditorOpened` or
`EditorFailed` within `kReplyTimeoutMs` (5000 ms, `host_control.h`). Headless
tests cover the state machine with a fake display; they cannot show a window
placed by a compositor or focus returning to the UI.

## Decision

1. No new design. Nothing in the engine, the host, the contract or the UI
   changes because of this record.
2. The run follows `docs/qa/plugin-editor-display-run.md` exactly. Every
   scenario in that file is either recorded with its observed value or marked
   as not run, with the reason.
3. Recorded per scenario: the `OpenEditor` reply time in milliseconds, where
   the window was placed, whether focus returned to the UI after close, and the
   exact reason text shown on `Failed`.
4. The results table in that file is filled by the operator who ran it and
   committed with the date and the display stack (WSLg or labwc, version).
5. The run does not use the owner's running engine. Its runtime directory is
   isolated (`XDG_RUNTIME_DIR` set to a fresh directory), as with the
   screenshot runs.

## Rationale

The risk left is not in the code paths the tests reach; it is in what a
compositor and an operator see. A written, fixed checklist with recorded
numbers makes the run repeatable and lets a later regression be compared with
it, without deciding anything new now.

## Consequences

- The editor item keeps an open part, "the display run itself", until the
  results table holds a real run.
- A failure found in the run is a bug against ADR-0088, routed to the area
  owner; it is not fixed by changing this ADR.
- No protocol number is reserved by this record.

## Alternatives rejected

- Automating the window check under a virtual X server: it would not show the
  compositor placement or focus behaviour that the run exists to check.
- Writing a new ADR for any change the run might suggest: a change found in the
  run gets its own ADR when it is decided.
