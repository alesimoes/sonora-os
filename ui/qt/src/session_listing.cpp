// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_listing.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <string>

#include "session_files.h"
#include "sonora/model/session_file.h"

namespace sonora::ui {

namespace {

QString hidden_path(const QString& dir) {
    return QDir(dir).filePath(QStringLiteral(".hidden-sessions"));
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

}  // namespace sonora::ui
