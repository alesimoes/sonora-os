// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_listing.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimeZone>
#include <algorithm>
#include <string>

#include "session_files.h"
#include "sonora/model/session_file.h"

namespace sonora::ui {

namespace {

QString hidden_path(const QString& dir) {
    return QDir(dir).filePath(QStringLiteral(".hidden-sessions"));
}

QString recent_path(const QString& dir) {
    return QDir(dir).filePath(QStringLiteral(".recent-sessions"));
}

// A rotated backup is a copy: when it was kept is in its name, in UTC.
QDateTime kept_at(const QFileInfo& f) {
    static const QRegularExpression stamp(QStringLiteral(R"(\.(\d{8}-\d{6})(-\d+)?$)"));
    const QRegularExpressionMatch m = stamp.match(f.completeBaseName());
    if (m.hasMatch()) {
        QDateTime at = QDateTime::fromString(m.captured(1), QStringLiteral("yyyyMMdd-HHmmss"));
        at.setTimeZone(QTimeZone::utc());
        if (at.isValid()) return at.toLocalTime();
    }
    return f.lastModified();
}

bool write_hidden(const QString& dir, const std::set<QString>& keep) {
    QFile out(hidden_path(dir));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    for (const QString& f : keep) out.write((f + QLatin1Char('\n')).toUtf8());
    return out.error() == QFileDevice::NoError;
}

}  // namespace

SessionSummary summarize_session(const QString& file) {
    SessionSummary s;
    s.modified = QFileInfo(file).lastModified();
    std::string bytes, why;
    model::Loaded loaded;
    if (!read_session_file(file, bytes, loaded, why)) {
        s.problem = QStringLiteral("cannot be read: ") + QString::fromStdString(why);
        return s;
    }
    s.sample_rate = static_cast<int>(loaded.snapshot.settings.sample_rate);
    s.tracks = static_cast<int>(loaded.snapshot.edit->tracks.size());
    const QDir folder(session_folder_of(file));
    if (loaded.snapshot.sources != nullptr) {
        for (const model::Source& src : loaded.snapshot.sources->sources) {
            if (!QFileInfo::exists(folder.filePath(QString::fromStdString(src.path)))) {
                ++s.missing_files;
            }
        }
    }
    return s;
}

std::set<QString> hidden_sessions(const QString& sessions_dir) {
    std::set<QString> out;
    QFile in(hidden_path(sessions_dir));
    if (!in.open(QIODevice::ReadOnly)) return out;
    for (const QString& line : QString::fromUtf8(in.readAll()).split(QLatin1Char('\n'))) {
        if (!line.isEmpty()) out.insert(line);
    }
    return out;
}

bool hide_session(const QString& sessions_dir, const QString& file) {
    std::set<QString> keep = hidden_sessions(sessions_dir);
    keep.insert(QFileInfo(file).absoluteFilePath());
    return write_hidden(sessions_dir, keep);
}

bool unhide_session(const QString& sessions_dir, const QString& file) {
    std::set<QString> keep = hidden_sessions(sessions_dir);
    if (keep.erase(QFileInfo(file).absoluteFilePath()) == 0) return true;
    return write_hidden(sessions_dir, keep);
}

QStringList recent_sessions(const QString& sessions_dir) {
    QFile in(recent_path(sessions_dir));
    if (!in.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(in.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

bool remember_recent_session(const QString& sessions_dir, const QString& file) {
    const QString path = QFileInfo(file).absoluteFilePath();
    // One path a line: a name with a line break in it could not be read back.
    if (path.contains(QLatin1Char('\n'))) return false;
    QStringList keep = recent_sessions(sessions_dir);
    if (!keep.isEmpty() && keep.first() == path) return true;
    keep.removeAll(path);
    keep.prepend(path);
    QFile out(recent_path(sessions_dir));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    for (const QString& f : keep.mid(0, kMaxRecentSessions)) out.write((f + QLatin1Char('\n')).toUtf8());
    return out.error() == QFileDevice::NoError;
}

std::vector<SessionVersion> list_session_versions(const QString& file) {
    std::vector<SessionVersion> out;
    const QFileInfo saved(file);
    if (saved.isFile()) {
        out.push_back({QStringLiteral("As last saved"), saved.absoluteFilePath(), saved.lastModified(), false});
    }
    std::string bytes, why;
    model::Loaded loaded;
    QString autosave;
    if (read_session_file(file, bytes, loaded, why) && newer_autosave(file, loaded.save_generation, autosave)) {
        out.push_back({QStringLiteral("Autosave, newer than the saved file"), saved.absoluteFilePath(),
                       QFileInfo(autosave).lastModified(), true});
    }
    const auto first_other = static_cast<std::ptrdiff_t>(out.size());
    const QDir folder(session_folder_of(file));
    for (const QString& dir : {folder.absolutePath(), folder.filePath(QStringLiteral("Session File Backups"))}) {
        for (const QFileInfo& f : QDir(dir).entryInfoList({QStringLiteral("*.sonora")}, QDir::Files)) {
            if (f.absoluteFilePath() == saved.absoluteFilePath()) continue;
            if (f.fileName().endsWith(QStringLiteral(".autosave.sonora"))) continue;
            out.push_back({f.completeBaseName(), f.absoluteFilePath(), kept_at(f), false});
        }
    }
    std::stable_sort(out.begin() + first_other, out.end(),
                     [](const SessionVersion& a, const SessionVersion& b) { return a.modified > b.modified; });
    return out;
}

QString session_file_in(const QString& path) {
    if (!QFileInfo(path).isDir()) return path;
    const QDir folder(path);
    const QString own = folder.filePath(folder.dirName() + QStringLiteral(".sonora"));
    if (QFileInfo(own).isFile()) return own;
    const QStringList files = folder.entryList({QStringLiteral("*.sonora")}, QDir::Files);
    return files.size() == 1 ? folder.filePath(files.first()) : path;
}

}  // namespace sonora::ui
