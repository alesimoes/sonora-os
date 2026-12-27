# ADR-0303: The engine restores a newer autosave at the interface's request; the saved file stays the session's

- Status: Accepted (contract). The engine slice (restore, discard, final
  flush, rotation) and the interface slice (launch restore, status line,
  preferences) amend the Status when they land.
- Date: 2026-11-20
- Plan: `planning/plans/ui.autosave_restore.md`
- Amends: ADR-0018 (update of 2026-10-27: autosave is offered at open);
  composes with ADR-0204 (engine settings), ADR-0015 section 6 (saves paced
  during a take)

## Summary

- The owner's request: Sonora comes back in the last session as of its last
  autosave, and autosave stays quiet, in its own file.
- Restoring by the interface (Load the autosave, then Save As over the
  file) is rejected: a crash between the two leaves the user's file
  replaced or the session pointing at the autosave. The engine chooses the
  bytes that open.
- Protocol 105. `ModelAction::Load` may carry `restore_autosave`, encoded as
  `kLoadRestoreAutosavePrefix` before the absolute session file path
  (`api/autosave_restore.h`, as `kLoadTemplatePrefix`), so a Load without it
  is protocol 104's byte for byte. A decoder without options refuses the
  prefixed form: never a plain open of what asked for a restore.
- `CommandReply::restored_from_autosave_at`, Unix ms, 0 unless a restore
  Load opened the autosave.
- `ModelAction::DiscardAutosave` (9), "Revert to saved": the saved file
  opens again and the autosave is set aside by the rotated-name rule, never
  deleted. Refused with no saved file or during a take.
- `EngineSettings::autosave_keep`, default 5, 0 to 100, refusal
  `AutosaveKeep` (8): rotated autosave copies kept. The interface's
  "reopen last session" and "restore newer autosave" are interface
  preferences (QSettings), not engine settings.

## Decision

1. **Restore Load.** With the flag the engine compares the saved file with
   its autosave. Not newer (lower or equal `save_generation` and revision,
   or no autosave): the file opens, reply 0. Newer: the autosave's document
   opens, `session_file_` stays the saved path, `covered_revision_` is 0 so
   the document is dirty against the file, autosaves go on to the autosave
   file, and Save writes the saved file as today. A restore Load must name
   an absolute file: a new session, an unsaved folder or a template has no
   autosave to restore, and is refused in words at decode.
   *Update (2026-12-27):* a higher generation does not win when the
   autosave's modification time is before the file's: a writer that did not
   count its generation (the mix agent's save wrote 0) lost to an older
   autosave. The file opens, the autosave is kept and a notice names it.
2. **Never silent.** The reply's time is what the interface shows: one
   status line, "Restored from autosave HH:MM", with "Revert to saved". No
   dialog, no Notification. A successful autosave posts no event.
3. **No restore path writes the saved file.** Only Save and Save As do.
4. **Rotation.** `autosave_keep` rotated copies
   `<stem>.autosave.<yyyymmdd-hhmmss>.sonora` in "Session File Backups/",
   at most one per 5 minutes and only on a changed revision; the plain
   `<stem>.autosave.sonora` stays the newest, so older readers keep
   working. Rotated copies are skipped while a take is open until the cost
   on a USB stick is measured (plan section 4, unverified).
5. **Old clients.** A Load without the prefix behaves exactly as before; the
   engine answers DiscardAutosave NotImplemented until its slice lands.
   *Update (engine slice, `engine/control/src/session_restore.cpp`,
   `autosave_rotation.cpp`):* DiscardAutosave, the restore Load, the
   rotated copies and a last autosave at clean stop or last detach are
   built; the slice is in session-format.md "Autosave", "As built".
6. **Fake.** `FakeEngine::set_autosave(file, bytes, saved_at_ms)` scripts
   the pair; a restore Load opens those bytes and replies the time;
   DiscardAutosave opens the Load's file bytes again.

## Consequences

- One protocol bump for all of it; a peer of another version is refused at
  Hello. No state layout, session or window format change.
- The engine slice owns `engine/control/src/session_restore.{h,cpp}`; the
  interface slice removes the held "An autosave newer than this file" notice.

## Unverified

- Serialise and fsync cost of a 100-track autosave on the target stick
  while a take records, and whether a rotated write pushes the disk thread
  into an overrun (to be measured before rotated copies run during a take).
