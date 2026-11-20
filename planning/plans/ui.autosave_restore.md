# Plan: ui.autosave_restore - Opening Sonora brings back the session as of the last autosave, quietly

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Grouping: one feature, two PRs: the contract PR first (section 3), then ONE PR with engine + UI + tests (slices below). ADR-0303 reserved.

## 0. What exists today (investigated on main cfe595860)
- The engine already autosaves (ADR-0018 update 2026-10-27; session-format.md "Autosave"): `EngineControlServer::autosave_when_due()` hands a snapshot to the one saver thread (`SessionSaver::Kind::Autosave`), written by `ActiveFolder::autosave` to `Session File Backups/<stem>.autosave.sonora` by tmp + fdatasync + rename + folder fsync. It never touches the user's `.sonora`. Paced behind a disk-thread checkpoint during a take; one in flight; an unchanged revision writes nothing; period `--autosave-seconds` (server default 0; Preferences "Autosave every" and the engine settings store set it). An untitled session is autosaved as `<Untitled n>.autosave.sonora` in its folder and dropped at the first Save. An earlier run's autosave is never overwritten: it is set aside in Session File Backups (the crash's edits).
- Gaps against the owner's request:
  1. Restore is only OFFERED: `session_model_open.cpp` emits `openNotice("An autosave newer than this file is in ...: open it ...")` after every open (a held notice). Opening the autosave file itself makes it the session file, so the next Save overwrites the autosave and the real file stays stale (`newer_autosave()` returns false for it).
  2. No rotation of autosaves (one file, overwritten); "keep N" exists only for the Save backups.
  3. The UI never reopens the last session at launch (no last-session preference; only `import/lastFolder` is in QSettings). The engine starts in a fresh `Untitled` folder.
  4. Volume: the engine posts held `Notice` events for "Autosave failed", "autosave of an earlier run ... kept as" and the UI sends "Opened <file>" through `notice`, all reaching the Notifications panel. A successful autosave posts nothing today (good); keep it so.
  5. Incident 2026-11-20: a demo session overwrote the live session; the way back was the autosave newer than the file, by hand. #1052 closed the cause (`--demo` never reaches a live engine); this plan closes the way back.

## 1. Goal and user experience  (architect)
1. Autosave stays the engine's, in its own file, silent. Success: no toast, no Notifications entry, no focus change. A quiet status-bar indicator "saved 08:22" (text only, no popup). Failure only: the existing held Notice "Autosave failed ..." (Notifications panel), once until one succeeds.
2. Launch: the UI reads `session/last` (QSettings, written on every successful open/save/save-as of a named session, not for Untitled). If the engine is FRESH (untitled, no edits, no take open, no client session) the UI Loads that file with restore: if an autosave is newer than the file (higher `save_generation`, or higher revision), the autosave state is what opens. One non-modal line in the status bar, no dialog: "Restored from autosave 08:22" with a "Revert to saved" button. The session opens dirty (it differs from the saved file). Save writes the real `.sonora` normally and clears the autosave-derived state (the line disappears); "Revert to saved" loads the file without the autosave and sets the autosave aside (rotated, not deleted).
3. If the engine is already running a non-fresh session (UI reconnect, `--demo-on-engine`, a second UI), NOTHING is replaced: the UI attaches to what the engine has. This is the rule that would have protected the 2026-11-20 session.
4. Clean exit: a Save followed by exit leaves the autosave not newer than the file (the engine treats an autosave covered by a Save as stale via `covered_revision_`), so nothing to restore, no line. Exit with unsaved edits: the engine writes a last autosave before closing, so the next launch restores them (edits never lost; the saved file untouched).
5. Preferences (existing "Autosave every" row, plus "Reopen last session at launch" and "Restore newer autosave", both on by default; both off = launch as today).
Out of scope: autosave of untitled sessions to a new place (kept as is), autosave compare UI, cloud sync.
Acceptance: section 7 commands.

## 2. Design  (visual-designer)
N/A - one status-bar text and one inline button reusing existing session-strip styles; no new faceplate. Own names, no brands (`.claude/rules/design-faceplates.md`).

## 3. Contracts and integrations  (architect + owner engineer)
Needed: YES, small, its own PR first. Today `Load{file}` makes the loaded path the session file. Restore needs the engine to load the autosave BYTES while keeping the SAVED path as the session file and marking the document dirty against it. Doing that in the UI (Load the autosave, then Save As to the file) is rejected: a crash between the two steps leaves the user's file replaced, or the session pointing at the autosave.
- `contracts/` Load request gains `restore_autosave` (bool, default false; old clients unchanged); the Load reply gains `restored_from_autosave_at` (unix ms, 0 = not restored). Engine rule: with the flag, if the autosave is not newer, load the file and reply 0; if newer, load the autosave's document, set `session_file_` = the saved file and `covered_revision_` = 0 so it is dirty, autosaves keep going to the autosave file; Save then writes the file as today.
- New request `DiscardAutosave{}` ("Revert to saved"): the engine reloads the saved file and sets the autosave aside by the existing rotated-name rule.
- `reopen_last` and `restore_autosave` are UI preferences (QSettings), not engine settings; `autosave_interval_s` and a new `autosave_keep` (default 5) go through the existing engine settings store (ADR-0075 shape); if the store cannot take a new key without a wire change it rides the same protocol bump.
- Protocol: one bump for the Load fields and DiscardAutosave. Number: the COORDINATOR reserves it when launching the contract slice (not picked here). ADR-0303 (reserved by this plan, coordinator confirms) amends ADR-0018's autosave decisions.
- Fake engine: `FakeEngine` honours the flag from an in-memory pair (file bytes, autosave bytes) so UI tests need no real engine.
Deliverables: `contracts/` header + wire test, ADR-0303, fake, contract test, session-format.md "Autosave" amended (restore is applied by the flag, still never silent: the line plus Revert).
Reserved numbers: ADR-0303; protocol: coordinator to reserve.
Acceptance: contract test round-trips the new fields; an old-client Load (no flag) behaves exactly as before.

## 4. DAW core  (rt-engineer)
Engine control, NOT the audio path: the snapshot hand-off is a shared immutable pointer on the control thread; serialisation and I/O stay on the saver thread (existing). Nothing here may be reachable from `Session::process()`. Do not weaken the during-take pacing (ADR-0015 section 6, "Unverified 5").
- Rotation: `ActiveFolder::autosave` keeps the newest `autosave_keep` (default 5) as `<stem>.autosave.<yyyymmdd-hhmmss>.sonora` in Session File Backups, written like the backup rotation (reuse `rotated_backup_name()`); the plain `<stem>.autosave.sonora` stays the newest, so `autosave_file_of()` and older readers keep working. A rotated copy only when the revision changed and at most one per 5 minutes, so a 60 s period does not churn a USB stick.
- Final autosave at clean shutdown / UI detach with uncovered edits (flush the saver, as Save does).
- Restore on Load and `DiscardAutosave` per section 3.
- Event hygiene: a successful autosave posts nothing; "Autosaved, but ..." stays `post_transient`; failures stay held.
- Unverified, to MEASURE (hand to `researcher`): (a) cost of serialise + fsync of a 100-track session on the target USB stick while a take records; (b) whether a rotated write during a take pushes the disk thread into an overrun. Until measured, rotated copies are skipped while a take is open; only the plain autosave is paced as today.
Deliverables / paths: `engine/control/src/active_folder.cpp` (rotation), new `engine/control/src/session_restore.{h,cpp}` (restore, discard, final flush; `engine_control_server.cpp` is already large, do not grow it), `session_saver.*`.
Acceptance: section 7.

## 5. Plugins, DSP, host
N/A - no processor.

## 6. UI  (ui-engineer)
- `session/last` and the two preferences in QSettings; launch logic in new `ui/qt/src/session_restore.{h,cpp}` (engine client, settings and clock injected), called from `main.cpp` once the engine answers its first state; only when the engine is fresh (1.3).
- Remove the held `openNotice` "An autosave newer than this file..."; a plain File > Open of a file with a newer autosave restores the same way, with the line.
- Status bar: "saved HH:MM" from a quiet engine state field (last autosave time; no event, no Notification); the "Restored from autosave HH:MM [Revert to saved]" line, cleared on Save.
- "Opened <file>" goes to the status text only; the Notifications panel keeps repairs, missing media and failures.
Deliverables: `ui/qt/src/session_restore.*`, `session_model_open.cpp`, `main.cpp` (hook only), `ui/qt/qml/Main.qml` strip, `PreferencesWindow.qml`, `preferences.*`.
Acceptance: no Notification entry for a successful autosave or a normal open; the line and button exist; offscreen scene test.

## 7. Tests  (tester)
- engine/control (label `control`): autosaves write only the autosave file and the saved `.sonora` is byte-identical after N autosaves; rotation keeps exactly `autosave_keep` and never touches the saved file or the Save backups; the saver stopped between tmp and rename leaves the old autosave intact (reuse the existing saver fault injection); restore with a newer autosave opens the autosave state, the session file is the saved path, the document is dirty, Save then writes the file and the next autosave is not newer; a not-newer autosave opens the file; `DiscardAutosave` reloads the file and sets the autosave aside; a successful autosave posts no event (`test_control.cpp` event queue empty).
- Kill/restart (the owner's scenario), real server in-process over the fake audio backend: edit, wait on `autosaves()` (event, no sleep), destroy the server without Save and without the shutdown flush (simulated kill), start a new server on the same folder, restore Load with the flag: serialised document equals the last autosave; then kill DURING an autosave write: state equals the previous autosave.
- ui/qt (label `ui`): `test_session_restore.cpp` with FakeEngine: fresh engine + `session/last` restores; a non-fresh engine is not replaced (the 2026-11-20 case); missing file or folder falls back to Untitled with a status line, no dialog; missing media: session still opens, clips silent (engine.missing_source_plays_silence, merged); preferences off = old behaviour; Save clears the line; Revert loads the file; no Notification for autosave success.
- `tools/local-ci.sh --dry-run` contexts: engine-control, ui-qt, contracts (paste output in the PR).
Acceptance: `tools/micro-build.sh` on the branch, `ctest -L control` and `-L ui` green, output pasted; no wall-clock waits.

## 8. QA  (tester)
Edit, wait for "saved HH:MM", `kill -9` engine and UI, relaunch: the session is back with the line. Save, quit, relaunch: no line. Rename the saved session's folder: launch is Untitled with a status line, no dialog. Open the same session in a second UI: nothing replaced. Record a take while autosave fires: no overrun increase (needs the section 4 measurement). Screenshots not committed.

## 9. Quality checks
RTSan/ASan on the engine control tests; rt-safety-auditor confirms nothing new is reachable from `Session::process()`; code-reviewer focus: no autosave/restore path ever writes the saved file, atomicity, the fresh-engine rule; file size (new code in new files); docs: ADR-0303, session-format.md.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
contract PR -> engine, rotation and UI slices in parallel (UI on the fake) -> integrator -> one PR.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| contract (own PR) | rt-engineer | M | high | opus | feat/ui.autosave_restore-contract | origin/main | contracts/, fake, ADR-0303, session-format.md |
| engine restore + discard + final flush | rt-engineer | L | high | opus | sub/ui.autosave_restore/engine | contract branch | engine/control/ (new session_restore.*), tests |
| autosave rotation | rt-engineer | M | high | opus | sub/ui.autosave_restore/rotation | contract branch | active_folder.cpp, session_saver.*, tests |
| UI launch restore + strip + prefs | ui-engineer | L | med | sonnet | sub/ui.autosave_restore/ui | contract branch | ui/qt/src/session_restore.*, qml, preferences |
| notification hygiene | ui-engineer | S | low | haiku | sub/ui.autosave_restore/notices | contract branch | session_model_open.cpp, notice sites |
| kill/restart integration test | tester | M | med | sonnet | sub/ui.autosave_restore/tests | engine + ui slices | engine/control/tests, ui/qt/tests |
Integrator: integrator.
Single PR title: ui: opening Sonora restores the last autosave quietly, with Revert to saved (ADR-0303)

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Autosave interval | 60 s while edits exist, plus after each take; 0 = off stays |
| Copies kept | 5 (`autosave_keep`), at most one new copy per 5 min |
| Write while recording/rolling | only the plain autosave, paced behind a checkpoint as today; rotated copies skipped during a take until measured |
| What "last session" is | `session/last`, set on open/save/save-as of a named session; not Untitled |
| Folder or file missing at launch | start Untitled, one status line, no dialog |
| Media missing | session opens, clips silent |
| Engine already has a non-fresh session | attach, never replace |
| Autosave older than the file | ignored, no line |
| Restore on by default | yes, with the line and Revert; preferences to turn off |
| Untitled sessions | autosave as today in the Untitled folder, unchanged |
| Protocol number | coordinator reserves |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
