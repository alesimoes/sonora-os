# ADR-0163 — Loop catalog interfaces

Status: accepted.

## Summary

- New neutral module `common/loops` (header-only, no dependencies) holds the
  contract for the loop browser: `LoopEntry`, `LoopQuery`, `ILoopSource`,
  `ILoopAudition`, `ILoopInserter`, plus fakes for tests.
- Everything here runs off the audio thread; nothing enters
  `Session::process()`.
- No protocol change, no file-format change. `kProtocolVersion` untouched.

## Decision

- `ILoopSource` lists and searches entries. Empty query fields do not filter;
  text matches name or tags case-insensitively; BPM filters by a fractional
  tolerance and an entry with unknown BPM (0) never matches a BPM filter.
- `ILoopAudition` previews an entry at the session tempo; `start` returns
  false if it cannot play.
- `ILoopInserter` places an entry on a track at a frame position through the
  normal edit operations; it returns false on refusal.
- Real implementations (folder scanner, preview, inserter) follow in later
  slices of `logic.loop_browser`, and depend on this module, not the reverse.

## Amendment 2026-11-14: content source

Loop content comes only from `plugins/content/loops.json`, restricted to CC0,
CC-BY-4.0, CC-BY-SA-4.0 and own-original packs, each pinned by sha256 and
fetched or hosted, never vendored. Apple Loops (and any other proprietary
loop library) are never shipped or converted (ADR-0004).

## Amendment 2026-11-15: the real adapters (ADR-0260 for audition)

The panel's three interfaces now have real backends in `ui/qt`:

- `ILoopSource`: `FolderLoopSource` over the operator's loop folder
  (Preferences, `loop_folder`, preferences file version 4), the session's own
  `loops/` folder and `~/Loops`. The scan runs on a worker; only the finished
  list reaches the interface thread. Paths are made absolute.
- `ILoopAudition`: `EngineLoopAudition` sends `loop.preview.start/stop`
  (ADR-0260). The refusal is the engine's own words, held by the panel. The
  stretch is varispeed, so the panel itself says the pitch follows the tempo
  when the ratio is outside 0.5 %.
- `ILoopInserter`: `ImportLoopInserter` over the Import Audio importer, one
  undo step ("Insert Loop"), on the selected audio track when its channels
  match, else a new track, at the edit insertion. The loop is NOT time-stretched
  on Insert yet; the panel says so when its tempo is not the session's.

`ILoopAudition` and `ILoopInserter` gain `refusal()` (default empty) so the
panel can show why a call returned false. The window command is
`window.loops` (Interface domain); Logic's key is O, ours in Pro Tools is
`ctrl+alt+o`.
