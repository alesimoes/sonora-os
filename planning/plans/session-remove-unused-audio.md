# Plan: session-remove-unused-audio - Remove unused audio (and unused tracks)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-07
Owner request 2026-12-07: "uma opção para remover todas as tracks que não
estão sendo usadas". Read as unused audio files of the session (primary);
unused tracks covered as a small option (ADR-0358 §5).
Existing on main: nothing removes media. `session_saver` cleanup prunes
only superseded state files; `orphan_offer` (ADR-0018 §6) offers takes for
placement; no keymap entry, no UI command. No BACKLOG line exists: the
coordinator adds one with this id.

## 1. Goal and user experience  (architect)
Session menu > "Remove Unused Audio..." (also Audio Files/Clip List context
menu). Flow: engine scans -> dialog lists every file with kind, size,
date and a checkbox (all ticked), total size, and the reason line "not
referenced by any playlist, comp, undo step or session file in this
folder". Buttons: "Move to Session Trash" (default), Cancel. Session menu
> "Session Trash..." lists batches: Restore, Empty Trash (confirmation
names the size freed, irreversible). Edit menu > "Remove Unused Tracks"
(undoable). Disabled while recording.
Out of scope: plugin state files, files outside the session folder,
system trash, cross-session dedup.
Acceptance: QA scenarios of section 8.

## 2. Design  (visual-designer)
N/A - standard dialog in the existing Qt dialog style (Missing Media
dialog `ui/qt/missing_media.cmake` is the model); no faceplate.

## 3. Contracts and integrations  (architect + rt-engineer)
ADR-0358. `contracts/api`: `ScanUnusedMedia`, reply `UnusedMediaReport`
{token, entries[path, bytes, kind, mtime], total_bytes, refused_reason};
`RemoveUnusedMedia{token, mode move|purge, paths}`; `ListSessionTrash`,
`RestoreTrash{batch}`; errors stale_token, recording, unparsable_session
(file named). Fake engine answering from a fixture; wire round-trip test.
Reserved numbers: ADR-0358; protocol 121 (coordinator confirms at launch);
session format unchanged.
Acceptance: `ctest -L contracts` green; `CHECK(kProtocolVersion == 121)`.

## 4. DAW core  (rt-engineer)
`engine/control/include/sonora/media_references.h` (reference set builder,
pure, injected `SessionFileParser` and `FolderLister`),
`unused_media_scan.h/.cpp`, `session_trash.h/.cpp` (rename, manifest,
fsync, restore, purge), dispatch in a new
`engine_control_server_media.cpp` (no growth of dispatch file past 500
lines). Runs on the control thread's worker as `find_orphan_takes()`;
nothing on the audio thread. Orphan scan, Save As and gather skip `Trash/`.
Acceptance: every rule of ADR-0358 §2 has a unit test where the file is
kept; stale token and recording refusals tested.

## 5. Plugins, DSP, host
N/A - no processor involved; plugin state is out of scope.

## 6. UI  (ui-engineer)
`ui/qt/src/unused_media_dialog.*`, `session_trash_dialog.*`, menu items,
`remove_unused_tracks` command over the existing track delete;
keymap ids `session.remove_unused_audio`, `edit.remove_unused_tracks`
(no default key; both `protools.json` and `logic.json`).
Acceptance: dialog tests with the fake engine of section 3.

## 7. Tests  (tester)
Engine integration: a session with alternate playlist, comp lane, muted,
hidden, inactive, frozen track, an undone recording, an autosave naming an
otherwise-unused take, a second `.sonora` in the folder, an open take ->
none listed; one truly unused take -> listed, moved, restored byte-equal,
purged. Corrupt autosave -> scan refused. Labels `control`, `ui`.

## 8. QA  (tester)
Record 3 takes, keep 1 on the timeline, 1 on an alternate playlist, undo
the third: nothing is listed until the undo history is gone (reopen without
the autosave naming it). Only the undone take is listed then. Move, reopen, restore, purge; confirm space freed.
Try during record: refused.

## 9. Quality checks
rt-safety-auditor confirms no new call on the audio path; TSan on the
control tests; code-review focus: the reference set's completeness
(any reader of a source path not in the set is a blocking finding).

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; ADR-0008 §1 (filesystem calls through
`common/platform`).

## 11. Dependencies and order
contract PR -> engine + UI in parallel -> integrator -> one PR.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A contract + fake | rt-engineer | S | high | opus | feature/unused-media-contract | main | contracts/api |
| B reference set + scan | rt-engineer | L | high | opus | feature/unused-media/engine | A | engine/control |
| C session trash | rt-engineer | M | high | opus | feature/unused-media/engine | A | engine/control |
| D dialogs + menus + keymaps | ui-engineer | M | med | sonnet | feature/unused-media/ui | A | ui/qt, keymaps |
| E remove unused tracks | ui-engineer | S | med | sonnet | feature/unused-media/ui | main | ui/qt |
| F tests + QA | tester | M | med | sonnet | feature/unused-media | B-E | tests |
Delivery grouping: A is its own small PR; B-F ship as one PR (one
control + ui gate). Integrator: the B/C rt-engineer.
Single PR title: "session: remove unused audio to a session trash, restore and purge (ADR-0358)".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Which reading of "tracks"? | Audio files primary; unused tracks as a small extra command |
| Trash location | `<session>/Trash/<date>/`, not system trash |
| Permanent delete | Separate "Empty Trash", own confirmation |
| Unparsable session file in folder | Refuse the scan, name the file |
| Undo history kept across reopen? | Only what is in memory/autosave; both counted |
| Sidecars of kept sources | Kept; orphan sidecars listed as `sidecar` |
| Scan too slow on USB (ADR Unverified 1) | Researcher measures; over 2 s -> worker + progress events |
| Auto-empty trash | Never automatic |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
