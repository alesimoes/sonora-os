// SPDX-License-Identifier: GPL-3.0-or-later
//
// Showing a bounce's result in the desktop's file manager (ADR-0306, ui plan
// ui.bounce_result section 1 A). The path comes off the wire, so it is checked
// here before anything is handed to the desktop: it must exist, be what the
// caller asked for, and lie inside the session folder once symlinks are
// resolved. Nothing here runs a program on the file: no QProcess, no shell,
// no system(); the desktop is asked to show a folder, or to select a file in
// its file manager (org.freedesktop.FileManager1.ShowItems, arguments are
// data).
#pragma once

#include <QString>

namespace sonora::ui {

enum class RevealWhat { Folder, File };

struct RevealCheck {
    bool ok = false;
    QString path;  // canonical, set when ok
    QString why;   // the operator's words, set when not ok
};

// `session_root` is the session folder the engine announced; empty is a
// refusal (nothing can be proven to lie inside it).
RevealCheck check_reveal(const QString& session_root, const QString& path, RevealWhat what);

// False when the desktop has no handler.
bool open_folder_in_file_manager(const QString& canonical_folder);
// False when no file-manager service is there (or QtDBus is not built).
bool show_file_in_file_manager(const QString& canonical_file);

}  // namespace sonora::ui
