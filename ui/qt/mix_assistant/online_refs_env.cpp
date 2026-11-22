// SPDX-License-Identifier: GPL-3.0-or-later
#include "online_refs_env.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>

namespace sonora::ui {

QString default_online_refs_base() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) +
           QStringLiteral("/sonora/online-refs");
}

QString default_references_file() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/sonora/references.json");
}

OnlineRefsEnv make_online_refs_env(const QString& base) {
    OnlineRefsEnv env;
    env.make_dir = [base]() -> std::string {
        const QFile::Permissions owner_only = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
        if (!QDir().mkpath(base)) return {};
        QFile::setPermissions(base, owner_only);
        const QString dir = base + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::Id128);
        if (!QDir().mkdir(dir) || !QFile::setPermissions(dir, owner_only)) return {};
        return dir.toStdString();
    };
    env.remove_dir = [base](const std::string& dir) {
        const QString d = QString::fromStdString(dir);
        // Only ever inside the base: a wrong argument deletes nothing.
        if (d.startsWith(base + QLatin1Char('/'))) QDir(d).removeRecursively();
    };
    env.sweep = [base]() {
        const QDir b(base);
        for (const QString& name : b.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            QDir(b.filePath(name)).removeRecursively();
    };
    env.file_size = [](const std::string& path) -> std::uint64_t {
        return std::uint64_t(QFileInfo(QString::fromStdString(path)).size());
    };
    env.now_utc = []() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString(); };
    env.today_local = []() { return QDate::currentDate().toString(Qt::ISODate).toStdString(); };
    return env;
}

}  // namespace sonora::ui
