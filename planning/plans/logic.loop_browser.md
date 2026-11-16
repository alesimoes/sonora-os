# Plan: logic.loop_browser - Loop browser with tagged, tempo-following loops

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-15

State on origin/main (checked 2026-11-15): #686 merged the contract
(`common/loops`, ADR-0163: `ILoopSource`/`ILoopAudition`/`ILoopInserter`,
fakes), the folder scanner and metadata parsers (`loop_scan`, `loop_meta`,
`loop_filter`), `LoopBrowserModel`, `ui/qt/qml/LoopBrowser.qml`, the
`loop_browser` scene and its screenshot. `plugins/content/loops.json` exists
with `"packs": []`. What is NOT done: nothing real behind audition and
insert (the scene wires the fakes), the panel is not reachable from the app,
no loop content is listed. The item stays `todo` until the whole path below
works; this plan finishes it as ONE feature.

## 1. Goal and user experience  (architect)
Open Loops from the Edit window (View menu and a keymap command, our own
name `window.loops`). The panel lists the loops found in the user's loop
folders (a path in Preferences, default `<session>/loops` plus `~/Loops`) and
in installed content packs. Filters: text, category, key, "match tempo". Play
(audition) previews the loop at the session tempo; Insert places it on the
selected audio track (a new track if none) at the playhead, stretched to the
session tempo, as a normal undoable edit.
Out of scope: Apple Loops or any proprietary loop format (ADR-0004; only
WAV/AIFF/FLAC with our sidecar JSON, filename tokens and the published ACID
chunk already parsed by `loop_meta`); drag-and-drop from the panel; key
transposition (key is a filter only); downloading packs (they are fetched by
the installer step, not by the panel).
Acceptance: with a folder of three WAV loops, Loops lists them, a BPM filter
narrows the list, Insert puts a region on the track and Undo removes it.

## 2. Design  (visual-designer)
N/A - panel and scene exist (#686). Only a "Loop folders" row in Preferences
(text path, same row type as the existing path rows).
Deliverables: `docs/images/sonora-ui-loop-browser.png` regenerated if the
panel changes; Preferences screenshot.
Acceptance: pictures opened and listed in the PR.

## 3. Contracts and integrations  (architect + owner engineer)
Audition must make sound through the engine process (ADR-0007: engine and UI
are separate), so a wire message is needed: `loop.preview.start {path,
gain, bpm_ratio}` / `loop.preview.stop`, a reply and an event
`loop.preview.ended`. ADR-0260 records: the preview is a single voice fed
from a buffer the disk thread decoded (and time-stretched offline through the
`time.elastic` renderer) BEFORE it starts; the RT path only reads a
preallocated buffer, no allocation, lock or file I/O; start fails loudly
(reply refusal with reason) when the file cannot be decoded or the buffer
exceeds the preallocated preview size (default 60 s stereo); preview output
goes to the monitor bus, never to a recording path, and never runs while
recording (refused: a take must not be disturbed). Insert needs no new wire:
it uses the import path (`audio_importer`) then the existing region ops.
The fake engine implements the three messages; the contract test covers
refusal while recording and a too-long file.
Deliverables / paths: `contracts/api/include/sonora/api/messages.h`,
`contracts/api/tests/test_loop_preview_wire.cpp`,
`brain/decisions/ADR-0260-loop-preview.md`, fake in the fake engine, INDEX line.
Reserved numbers: ADR 0260; protocol 88 (the coordinator confirms it is
still free at launch); format none. ADR-0261 not needed.
Acceptance: `ctest -L contracts` includes the new wire test.

## 4. DAW core  (rt-engineer)
Preview voice in the engine: a preallocated stereo buffer and a cursor owned
by the audio thread, handed over by a `RingBuffer`/atomic slot from the
control thread; summed into the monitor bus after the session mix; stopped
at the end (event queued through the existing engine-event ring) or on
record start. Disk-thread job: decode + offline stretch to `bpm_ratio`.
Deliverables: `engine/` preview voice and handler (new files, not appended to
`session.cpp`), `engine/tests/test_loop_preview.cpp`.
Acceptance: RTSan clean on the voice; a test shows start during recording is
refused and a 61 s file is refused with a reason; a regression that the
audio callback never allocates with a preview playing.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A for DSP (stretch reuses `time.elastic`). Content: `plugins/content/loops.json`
gets real pack entries (CC0, CC-BY-4.0, CC-BY-SA-4.0 or own-original only,
each pinned by sha256, fetched not vendored; ADR-0163 amendment). Needs the
researcher to find candidate packs and verify each licence text first.
Deliverables: researcher note in `brain/research/`, then `loops.json` entries;
a `tools/` check that every pack names licence, url and sha256.
Acceptance: schema check passes; no entry outside the licence allow-list.

## 6. UI  (ui-engineer)
Real `ILoopSource` (folder scan over `ILoopFileSystem`, off the UI thread,
rescan on Preferences change), `ILoopAudition` over the wire of section 3,
`ILoopInserter` over the importer and region ops, `window.loops` in
`keymaps/` (both maps) and the View menu, the Preferences row, the panel
mounted in `Main.qml`. Failure of audition or insert is the held notice
(already in the model), never a silent no-op.
Deliverables: `ui/qt/src/loop_sources.cpp/.h`, `loop_audition.cpp/.h`,
`loop_inserter.cpp/.h` (one domain each), edits to `Main.qml`,
`PreferencesWindow.qml`, `keymaps/*.json`.
Acceptance: `ctest -R loop` and the scene render; `docs/images` updated.

## 7. Tests  (tester)
Unit with fakes for each real adapter (refusal paths included); an
integration test: scan a temp folder, insert, assert the region and its
undo. Labels per ADR-0007 s7 (loops, ui, engine, contracts). No wall-clock
waits.
Deliverables: `ui/qt/tests/test_loop_adapters.cpp`, the engine test above.
Acceptance: `tools/micro-build.sh` on the branch prints green for the
targets reached.

## 8. QA  (tester)
Three-loop folder, filter, audition on and off, audition refused while
armed and recording, Insert with no track selected, Undo, folder missing,
file unreadable.

## 9. Quality checks
RTSan on the preview voice; rt-safety-auditor reviews section 4; no file
past ~500 lines; docs: a user page for Loops, ADR-0163 pointer to ADR-0260.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`.

## 11. Dependencies and order
Grouped as one feature, in two PRs because a contract goes first
(`.claude/rules/branches-and-prs.md`): PR A the contract (small, merged
first), then PR B everything else on one feature branch. The content slice
is separate and independent (researcher first); it may merge any time.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| contract: preview wire, ADR-0260, fake, test | architect + rt-engineer | M | high | opus | sub/logic.loop_browser/contract | main | contracts/api, brain/decisions |
| engine: preview voice | rt-engineer | M | high | opus | sub/logic.loop_browser/engine | contract | engine/ |
| ui: adapters, mount, prefs, keymap | ui-engineer | L | med | sonnet | sub/logic.loop_browser/ui | contract | ui/qt, keymaps |
| content: research then loops.json | researcher, then plugin-engineer | S | low | haiku for entries (researcher is pleno) | sub/logic.loop_browser/content | main | brain/research, plugins/content |
Integrator: ui-engineer merges engine + ui into feat/logic.loop_browser.
Single PR title: logic.loop_browser.rest: Loops panel reaches audition, insert and folders (protocol 88, ADR-0260); content packs a separate PR

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Can the `time.elastic` offline renderer run on the engine's disk thread for a 60 s file in about 1 s? (assumption, unmeasured; researcher measures) | If too slow, preview plays unstretched with a visible "not at session tempo" notice |
| Is there a free monitor bus on a USB-card-only setup? (unverified) | Mix into the main out, refused while recording |
| Which packs are acceptable? | Only what the researcher shows with a licence file and sha256 |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
