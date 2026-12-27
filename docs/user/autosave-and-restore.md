# Autosave, the last session and Revert to saved

## What it is

The engine autosaves your session in its own file, never over your saved file.
When you start Sonora it can come back to the last session as of its latest
autosave, quietly (ADR-0303).

## How to use it

- **Autosave.** Every 60 seconds by default, only when something changed. No
  dialog and no message. Set it in Settings > Session > Engine settings,
  "Autosave every".
- **Copies.** Besides the newest autosave, Sonora keeps rotated copies named
  `<name>.autosave.<yyyymmdd-hhmmss>.sonora` in `Session File Backups/`: at
  most one per 5 minutes, and only if the session changed. "Autosave copies
  kept" is 5 by default (0 to 100).
- **At launch.** Settings > Session > At launch has two switches, both on by
  default:
  - Reopen last: open the last session that has a file name.
  - Use autosave: if its autosave is newer than the saved file, open that.
- **Restored.** The status line reads "Restored from autosave HH:MM" with a
  **Revert to saved** button. The session then counts as modified.
  Revert to saved opens the saved file again and sets the autosave aside under
  a rotated name; it is not deleted. The line goes when you save or open
  another session.
- A last autosave is written when the engine stops cleanly, and when the last
  window detaches.

## Limits

- An Untitled session has no file, so Sonora does not reopen it by itself. If it
  was autosaved and never saved, the next start asks "Untitled 3 was never saved.
  Recover it?". **Recover** brings back its last autosave, unsaved: save it to
  keep it. **Not now** leaves it in File > Open, under Unsaved recordings.
- If the last session's file is gone, Sonora says so and starts a new one.
- If the engine already holds a session (a reconnect, another window), the
  launch attaches to it and replaces nothing.
- Rotated copies are not written while a take is open. Measuring their cost on
  a USB stick is still open.
- If the autosave cannot be loaded, the saved file opens instead.

## What it does not do

- Autosave and restore never write your saved file. Only Save and Save As do.
- Revert to saved is refused with no saved file, or during a take.
