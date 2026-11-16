# ui.import_foreign_session follow-up: the system's file dialog

Status: approved (owner, 2026-11-16, reported while using the screen)
Grade: M, risk low (one panel) -> pleno.

## Problem
File > Import > Session... (PR #895) browses with a file browser drawn in the
app. The owner finds it strange; Pro Tools uses the platform's dialog.

## Scope
- `QtQuick.Dialogs` `FileDialog` (the xdg-desktop-portal / GTK dialog on GNOME)
  with filters "Sessions (*.ptx *.aaf *.omf *.mid)" and one per format.
- Last folder remembered (QSettings); default ~/Sessions, else ~.
- After the choice, a compact sheet: source, format, editable new-session name,
  location, Import / Cancel; then progress and the report as before.
- `--kiosk` or no portal on the session bus: the simple browser stays, chosen
  automatically (`file_portal.cpp`, QtDBus).
- Every import failure is readable: the full reason in the panel and on stderr
  prefixed `sonora-ui: import:`; a converter that throws becomes a held reason.
- `qml6-module-qtquick-dialogs` in `tools/Dockerfile.ui` and the ISO list.

## Out of scope
Changing the conversion itself; the Import Session Data (Sonora folder) panel.

## Tests
`ui_import_foreign`: start folder and filters, remembered folder, URL choice,
Change..., throwing and silent converters. Scenes: `edit-import-session`
(sheet), `edit-import-session-done`, new `edit-import-session-browser`.
