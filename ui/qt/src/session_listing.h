// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Open dashboard shows about one saved session, read from its file
// without opening it: rate, track count, when it was last saved, and whether
// audio it names is gone. Plus the "remove from list" memory, which only
// hides a row: the session folder is never touched.
#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <set>
#include <vector>

namespace sonora::ui {

struct SessionSummary {
    int sample_rate = 0;       // 0 when the file could not be read
    int tracks = -1;           // -1 when the file could not be read
    int missing_files = 0;     // audio sources whose file is not in the folder
    QDateTime modified;
    QString problem;           // why the file could not be read, else empty
};

// Reads `file` (a .sonora). A file that cannot be read is a summary with a
// problem, never an exception: the dashboard shows the row with the reason.
SessionSummary summarize_session(const QString& file);

// The session files the operator removed from the list, kept in
// `<sessions dir>/.hidden-sessions` one absolute path a line. A dotfile, so
// no session lister mistakes it for a session.
std::set<QString> hidden_sessions(const QString& sessions_dir);
bool hide_session(const QString& sessions_dir, const QString& file);
// A session saved again is wanted again: showing it clears its mark.
bool unhide_session(const QString& sessions_dir, const QString& file);

// Sessions opened or saved outside the folders the dashboard lists, newest
// first, in `<sessions dir>/.recent-sessions`, one absolute path a line.
inline constexpr int kMaxRecentSessions = 12;
QStringList recent_sessions(const QString& sessions_dir);
bool remember_recent_session(const QString& sessions_dir, const QString& file);

// One file "Versions" offers for a session.
struct SessionVersion {
    QString name;
    QString file;
    QDateTime modified;
    bool restore = false;  // open `file` as of its newer autosave
};

// `file` as saved, its autosave when that is newer, then every other session
// file of its folder and of "Session File Backups/", newest first. The live
// autosave is only ever the second: opened by itself it would be a file the
// engine is still writing.
std::vector<SessionVersion> list_session_versions(const QString& file);

// The session file `path` means: itself, or for a session folder the file
// named after it, or its only one.
QString session_file_in(const QString& path);

}  // namespace sonora::ui
