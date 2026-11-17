// SPDX-License-Identifier: GPL-3.0-or-later
#include "folder_picker.h"

#include <QDir>
#include <QFileInfo>
#include <QVariantMap>
#include <algorithm>
#include <utility>

namespace sonora::ui {
namespace {

QVariantMap place(const QString& name, const QString& path) {
    return {{QStringLiteral("name"), name}, {QStringLiteral("path"), path}};
}

// Home, then where Debian mounts a USB drive or a card.
QVariantList default_places() {
    QVariantList out{place(QStringLiteral("Home"), QDir::homePath())};
    const QString user = qEnvironmentVariable("USER");
    const QString media = QStringLiteral("/media/") + user;
    const QString run_media = QStringLiteral("/run/media/") + user;
    if (!user.isEmpty() && QFileInfo(media).isDir()) {
        out << place(QStringLiteral("Drives"), media);
    } else if (!user.isEmpty() && QFileInfo(run_media).isDir()) {
        out << place(QStringLiteral("Drives"), run_media);
    }
    const QString mnt = QStringLiteral("/mnt");
    if (QFileInfo(mnt).isDir()) out << place(mnt, mnt);
    return out;
}

}  // namespace

FolderPicker::FolderPicker(QObject* parent, QVariantList places)
    : QObject(parent), places_(places.isEmpty() ? default_places() : std::move(places)) {}

void FolderPicker::show(const QString& start) {
    QString at = start.isEmpty() ? QDir::homePath() : QDir::cleanPath(start);
    while (!QFileInfo(at).isDir()) {
        const QString parent = QFileInfo(at).absolutePath();
        if (parent == at || at.isEmpty()) {
            at = QDir::homePath();
            break;
        }
        at = parent;
    }
    shown_ = true;
    list(at);
}

void FolderPicker::hide() {
    if (!shown_) return;
    shown_ = false;
    emit changed();
}

void FolderPicker::go(const QString& path) {
    if (QFileInfo(path).isDir()) list(QDir::cleanPath(path));
}

void FolderPicker::enter(const QString& name) {
    if (name.isEmpty() || name.contains(QLatin1Char('/'))) return;
    go(QDir(folder_).filePath(name));
}

void FolderPicker::up() {
    QDir d(folder_);
    if (d.cdUp()) list(d.absolutePath());
}

void FolderPicker::list(const QString& path) {
    folder_ = QDir(path).absolutePath();
    // Hidden folders are left out, as a file manager does: a take folder
    // under ".cache" is not one the operator meant.
    folders_ = QDir(folder_).entryList(QDir::Dirs | QDir::NoDotAndDotDot,
                                       QDir::Name | QDir::IgnoreCase);
    // Windows marks hidden by attribute, not by a leading dot, so the
    // filter alone lets ".cache" through there.
    folders_.erase(std::remove_if(folders_.begin(), folders_.end(),
                                  [](const QString& n) { return n.startsWith('.'); }),
                   folders_.end());
    emit changed();
}

}  // namespace sonora::ui
