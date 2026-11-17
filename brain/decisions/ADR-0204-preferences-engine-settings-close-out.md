# ADR-0204: Preferences engine settings, close-out of ADR-0075

Status: Accepted (amends ADR-0075; does not edit it).

## Summary

ADR-0075 and its code merged in #597 (Preferences v2, click and count-off applied from `transport_flags`). What is left (autosave interval, backup count, AutoMatch time, audio device, buffer) needs wire messages. No protocol number is reserved, so this feature closes as partial and the rest waits for a protocol reservation.

## Context

The BACKLOG lines for autosave, backups and AutoMatch time are still open. Each needs an engine setter and a state-block field, which is a protocol bump owned jointly with rt-engineer.

## Decision

1. Ship nothing further in the UI: a control with no engine behind it would lie (ADR-0075 section 1).
2. When a protocol number is reserved, one contract PR defines a single `engine_settings` message (set and report) covering the five settings; the UI then shows them read-write.
3. The setters validate at engine start-up and refuse loudly; none may change on the audio thread.

## Rationale

One message for five settings avoids five bumps. Waiting costs nothing: operators already get click/count-off persistence.

## Consequences

- Autosave, backup and AutoMatch BACKLOG lines stay open.
- Unverified: whether the device/buffer change needs a PipeWire graph restart; the researcher measures the restart gap on target hardware.

## Alternatives rejected

- **Five separate messages:** five bumps for one window.
- **UI-only storage of the values:** the engine would ignore them.

## Amendment 2026-11-14: the contract, protocol 71

Protocol 71 was reserved (70 is another PR's), so decision 2 lands as
`contracts/api/include/sonora/api/engine_settings.h`. Decision 1 ends with
it for the UI slice that builds on this contract.

1. **Messages.** `EngineSettingsSet` (client to engine, wire type 11) carries
   all five values, unchanged ones included, so a set never depends on what
   the engine held. `EngineSettingsReport` (engine to client, wire type 12)
   answers it by `seq`, and with seq 0 tells a client what the engine holds
   after Hello or when the values change from elsewhere. It lands in
   `Inbox::settings`. `EngineControl::send_settings()` is virtual, not
   pure: a control with no settings path returns 0 and the interface shows
   a held notice instead of waiting.
2. **Ranges** are those of the engine's own flags, so the window and
   `engine/app --help` agree: autosave interval 0 (off) to 86400 s, default
   60; backup count 0 (none) to 1000, default 20; AutoMatch 10 to 5000 ms,
   default 250; device id at most 256 bytes with no control byte, empty for
   the system default; buffer 0 (the backend's default) or 16 to 8192
   frames.
3. **Refusals.** `validate()` checks a set whole and names the first value
   out of range, its value and its range. The engine stores all or
   nothing: one bad value refuses the request, the report carries the
   values it kept, and **nothing is clamped**, because a clamped value is
   one the operator did not choose and would not see. Codes, fixed for
   good on the wire: 1 autosave interval, 2 backup count, 3 AutoMatch time,
   4 device id, 5 buffer, 6 not stored (valid, but the preferences file
   could not be written). The decoder refuses a code with no reason or a
   reason with no code, so a refusal always reaches the operator in words;
   the UI shows it as a held notice. The decoder does not check ranges, so
   an out-of-range set is refused in words rather than by dropping the
   connection.
4. **When they apply, never on the audio thread.** The engine keeps the
   values on its control thread (`EngineSettingsStore`). Autosave interval
   and backup count apply there at once, at the next timer and the next
   save. AutoMatch is a session's construction-time setting
   (`SessionConfig::touch_return_ms`) and applies at the next session open.
   Device and buffer apply at the next engine start. The report's `pending`
   flags (`kSettingsPendingSessionOpen`, `kSettingsPendingRestart`) say
   which held values the running engine does not use yet, so the window
   can say so.
5. **Fake.** `contracts/api/testing/include/sonora/api/fake_engine_settings.h`
   is header-only and apart from `FakeEngine`. It validates with the
   contract's `validate()`, stores or refuses whole, counts refusals, and
   works out `pending` against what it was told is running. Engine and UI
   tests inject it.

Still unverified: whether a device or buffer change needs a PipeWire graph
restart, and how long the gap is on the UMC1820. That goes to the
researcher; until it is measured, "next engine start" is the only promise.

## Amendment 2026-11-15: the default record folder, protocol 76

The last open part of `ui.workflow.preferences` is where recordings go.
Protocol 76 was reserved by the coordinator (72 to 75 are other work's).

1. **Meaning.** `EngineSettings::record_folder` is the absolute folder in
   which a *new* session's own folder ("Untitled", "Untitled 2", ...) is
   made, so that session's takes are recorded there. An open session keeps
   the folder it has and no take is ever moved: a session folder stays
   self-contained (ADR-0018). Empty means the engine's sessions folder, the
   behaviour before 76. It applies at the next File > New, template or
   start-up session. File > Open and the unsaved-recordings list look in
   it as well as in the sessions folder, so a session saved there, or an
   Untitled recording a crash left there, can be reopened.
2. **Wire.** The folder follows the buffer in both messages, as a u32
   length and its bytes, capped at 4096 (`kMaxRecordFolderBytes`, Linux's
   PATH_MAX). `SettingsRefusal::RecordFolder` is 7, fixed for good, and
   `kLastSettingsRefusal` moves to it. The report's pending flags gain
   `kSettingsPendingRecordFolder` (bit 2): the held folder is not the one
   new sessions go to. Hello refuses a peer of 75 or lower.
3. **Validation, in two halves.** The contract's `validate()` refuses a
   folder that is too long, holds a control byte, or is not absolute
   ("/..." on Linux; a drive or UNC path for the Windows port, ADR-0008),
   checked by text so `engine_settings.h` takes no `<filesystem>`. The
   engine then checks a *changed* folder on its control thread
   (`engine/control/record_folder.h`): it makes the folder if missing but
   **only its last component**, never missing folders above it, because an
   unplugged drive leaves its mount point as an ordinary writable folder on
   the system disk, and takes made under it would vanish beneath the drive
   once mounted; then it creates and removes a probe file, because
   permission bits do not reveal a read-only mount or a full card. A folder
   already held is not refused again, so an unplugged drive does not refuse
   a change of autosave; File > New checks it again and refuses in words
   while it is gone. Only an "Untitled" or "Untitled <n>" folder of the
   record folder may be entered as an unsaved recording without an
   "Audio Files" folder, never any other folder that is there.
4. **Start-up.** With no `--dir` and no `--sessions`, the start-up session
   is made in the record folder when it passes the check; otherwise in the
   sessions folder, and the engine says why as an `EventKind::Notice` (and
   on stderr). The engine still starts: a drive that is missing must not
   keep it from recording. Then the folder is held but not in use: the
   report carries `kSettingsPendingRecordFolder`, new sessions go to the
   sessions folder, and the window shows the folder in the caution colour
   with the words, never claiming takes go there. A set that keeps the
   folder checks it again and takes it once it can be used; a set that
   changes it takes the new one at once. `--sessions` (and `--dir`) win
   over the preference for their run, like every flag: the folder is
   reported as not in use, and only a set that changes it lifts that.
5. **Real time.** Nothing changes on the audio thread: the disk thread
   already writes into the session's folder, wherever it was made.
6. **Interface.** Setup > Preferences shows a Record folder row ("sessions
   folder" for none) with a typed field and a Browse button. The appliance
   has no desktop dialog, so the chooser is our own (`FolderPicker`, places
   Home and the removable-media roots, hidden folders skipped); it only
   browses, and the engine decides whether the folder is usable. A refusal
   is held in the window in the engine's words until the next choice.
