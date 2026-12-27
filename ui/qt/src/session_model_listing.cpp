// SPDX-License-Identifier: GPL-3.0-or-later
//
// SessionModel: what File > Open offers (the saved sessions, the ones opened
// from elsewhere, a session's versions, unsaved recordings) and opening one.
#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QVariantMap>
#include <set>
#include <string>

#include "session_files.h"
#include "session_listing.h"
#include "session_model.h"

namespace sonora::ui {

namespace {

const QString kDateFormat = QStringLiteral("yyyy-MM-dd HH:mm");

// The path one file has however it is spelled; a missing one keeps its own.
QString same_path(const QString& path) {
    const QString canonical = QFileInfo(path).canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(QFileInfo(path).absoluteFilePath()) : canonical;
}

// The sessions folder, then the record folder unless it is the same one.
QStringList session_roots(const QString& sessions, const QString& record) {
    QStringList roots{sessions};
    if (!record.isEmpty() && same_path(sessions) != same_path(record)) roots << record;
    return roots;
}

// Whether list_sessions(root) lists `file`.
bool listed_under(const QString& root, const QString& file) {
    return same_path(session_file_path(root, QFileInfo(file).completeBaseName())) == same_path(file);
}

}  // namespace

QVariantMap SessionModel::sessionRow(const QString& file) const {
    const SessionSummary s = summarize_session(file);
    QVariantMap m;
    m.insert(QStringLiteral("name"), QFileInfo(file).completeBaseName());
    m.insert(QStringLiteral("file"), file);
    m.insert(QStringLiteral("folder"), QFileInfo(file).absolutePath());
    m.insert(QStringLiteral("current"), file == file_);
    m.insert(QStringLiteral("modified"), s.modified.toMSecsSinceEpoch());
    m.insert(QStringLiteral("date"), s.modified.toString(kDateFormat));
    m.insert(QStringLiteral("rate"), s.sample_rate);
    m.insert(QStringLiteral("tracks"), s.tracks);
    m.insert(QStringLiteral("missing"), s.missing_files);
    m.insert(QStringLiteral("problem"), s.problem);
    m.insert(QStringLiteral("version"), false);
    return m;
}

QVariantList SessionModel::sessionList() const {
    QVariantList out;
    const std::set<QString> hidden = hidden_sessions(sessions_dir_);
    std::set<QString> seen;
    const auto add = [&](const QString& file) {
        if (!seen.insert(same_path(file)).second) return;
        // The open session is never hidden: the list must say where we are.
        if (file != file_ && hidden.count(QFileInfo(file).absoluteFilePath()) != 0) return;
        out << sessionRow(file);
    };
    for (const QString& root : session_roots(sessions_dir_, record_folder_)) {
        for (const SessionEntry& e : list_sessions(root)) add(e.file);
    }
    for (const QString& file : recent_sessions(sessions_dir_)) {
        // A stick that is not plugged in: back in the list when it is.
        if (QFileInfo(file).isFile()) add(file);
    }
    return out;
}

QVariantList SessionModel::sessionVersions(const QString& file) const {
    QVariantList out;
    for (const SessionVersion& v : list_session_versions(file)) {
        QVariantMap m;
        m.insert(QStringLiteral("name"), v.name);
        m.insert(QStringLiteral("file"), v.file);
        m.insert(QStringLiteral("folder"), QFileInfo(v.file).fileName());
        m.insert(QStringLiteral("current"), !v.restore && v.file == file_);
        m.insert(QStringLiteral("modified"), v.modified.toMSecsSinceEpoch());
        m.insert(QStringLiteral("date"), v.modified.toString(kDateFormat));
        // Not read: there can be tens of them, each the size of the session.
        m.insert(QStringLiteral("rate"), 0);
        m.insert(QStringLiteral("tracks"), -1);
        m.insert(QStringLiteral("missing"), 0);
        m.insert(QStringLiteral("problem"), QString());
        m.insert(QStringLiteral("version"), true);
        m.insert(QStringLiteral("restore"), v.restore);
        out << m;
    }
    return out;
}

bool SessionModel::removeFromSessionList(const QString& file) {
    return hide_session(sessions_dir_, file);
}

void SessionModel::rememberSession() {
    // A backup opened to look at is not the session to come back to.
    if (is_backup_file(file_)) return;
    emit lastSessionChanged(file_);
    for (const QString& root : session_roots(sessions_dir_, record_folder_)) {
        if (listed_under(root, file_)) return;
    }
    // Best effort: without it the session is still one Browse away.
    remember_recent_session(sessions_dir_, file_);
    unhide_session(sessions_dir_, file_);
}

bool SessionModel::openSession(const QString& file, bool discard) {
    std::string why;
    // A backup is asked for as it is, not as of its session's autosave.
    const bool restore = prefs_.restore_autosave && !is_backup_file(file);
    return run(openSessionFile(file, discard, why, restore), why);
}

bool SessionModel::openVersion(const QString& file, bool restore, bool discard) {
    std::string why;
    return run(openSessionFile(file, discard, why, restore), why);
}

QString SessionModel::sessionFileOfUrl(const QUrl& url) const {
    return session_file_in(url.toLocalFile());
}

QVariantList SessionModel::unsavedRecordingList() const {
    QVariantList out;
    for (const QString& root : session_roots(sessions_dir_, record_folder_)) {
        for (const RecordingEntry& e : list_unsaved_recordings(root)) {
            const QDateTime at = QFileInfo(e.autosave.isEmpty() ? e.folder : e.autosave).lastModified();
            QVariantMap m;
            m.insert(QStringLiteral("name"), e.name);
            m.insert(QStringLiteral("folder"), e.folder);
            m.insert(QStringLiteral("current"), e.folder == engine_folder_);
            m.insert(QStringLiteral("autosave"), e.autosave);
            m.insert(QStringLiteral("modified"), at.toMSecsSinceEpoch());
            m.insert(QStringLiteral("date"), at.toString(kDateFormat));
            out << m;
        }
    }
    return out;
}

bool SessionModel::openRecording(const QString& folder, bool discard) {
    std::string why;
    return run(openRecordingFolder(folder, discard, why), why);
}

}  // namespace sonora::ui
