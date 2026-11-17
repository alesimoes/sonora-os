# ADR-0275: Loops panel, finishing it: preview voice placement, adapters, content

Status: Accepted (architect, 2026-11-16). Builds on ADR-0260 (wire, protocol 88) and ADR-0163 (loops contract); changes neither.

## Summary
The preview stretches only the loop's own length, on a worker thread, unstretched within 0.5 percent of the session tempo; the voice lives in `engine/control` and `engine/core` as new files; the panel's three adapters are one domain each in `ui/qt/src`; packs are fetched, pinned and licence-listed, never vendored.

## Context
Research (`brain/research/2026-11-15-loop-browser.md`) measured Rubber Band offline at 3 to 19 s for 60 s of audio, so ADR-0260's "stretch before the voice starts" cannot assume 1 s for long files. Loops are 2 to 20 s, so the cost is bounded by the loop, not the 60 s cap. Measured on a loaded host; an idle rerun is open.

## Decision
1. Ratio within 0.5 percent of unity: decode only, no stretch. Otherwise render the loop's own length with the Rhythmic algorithm (Varispeed if the file is over 30 s), on the disk/worker thread, cached by (file hash, ratio). The start reply waits for the render; the panel shows "preparing" meanwhile and never blocks the UI thread.
2. Refusals stay ADR-0260's (recording, undecodable, too long); a render that fails is the undecodable refusal with the reason, never a silent unstretched play.
3. The voice: preallocated buffer and cursor, summed into the monitor bus; new files, not appended to `session.cpp`.
4. Panel adapters: `LoopSources` (scan off the UI thread, rescan on Preferences change), `LoopAudition` (wire), `LoopInserter` (importer then region ops, one undo step). Default folders `<session>/loops` and `~/Loops`.
5. Packs in `plugins/content/loops.json`: licence in {CC0, CC-BY-4.0, CC-BY-SA-4.0, own-original}, url, sha256 required; a tools check enforces it. Fetched by the installer step, never vendored (ADR-0004).

## Rationale
Bounding work by the loop length keeps start latency near 0.5 s and the RT path untouched; failing loudly keeps a take safe and the user informed.

## Consequences
First audition of a stretched loop waits about a render; later ones hit the cache. A pack list entry without licence fails the check.

## Alternatives rejected
- Stretch the whole 60 s cap: 3 to 19 s measured, unusable.
- Play unstretched on a slow render: silently wrong tempo, hides the failure.
- Stretch in the audio thread: allocates; forbidden.

## Unverified
Render time on an idle host and on the target USB-stick hardware (researcher/OS track); a free monitor bus on a card-only setup (default: main out, refused while recording).

## Amendment (2026-11-16): what landed, what is open

Recorded after #885 merged to main (`d78ceb2e4`). Decisions 1 to 5 stand unless listed here.

Landed in #885:
- The engine voice (Decision 3), its adapters and wiring (Decision 4), and the Preferences row for loop folders.
- Insert now stretches the loop through `audio.elastic` and is undoable as two steps (Decision 4 says one step; it is now two).
- Packs are seeded with two CC0 entries in `plugins/content/loops.json` (Decision 5); the licence and sha256 check applies to them.

Differs from Decision 1: the preview renders by Varispeed, not by the Rhythmic algorithm with a cache. Varispeed is what `engine/control/src/loop_preview_service.cpp` on main does today (`varispeed_rate`). The Rhythmic stretch and the (file hash, ratio) cache are not on main.

Open:
- Preview: Rhythmic stretch plus the render cache, as Decision 1 states. It is in `engine/control/src/loop_preview_service.cpp` and is held by active PR 893 until that merges.
- Own-original drum set for the packs (Decision 5 allows `own-original`; none is in the list yet).
- Render time on an idle host, and on the USB-stick target. The Unverified section still holds; #885 measured nothing new.
