// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_reveal.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QUrl>

#ifdef SONORA_UI_HAS_DBUS
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#endif

namespace sonora::ui {

namespace {

RevealCheck refuse(const QString& why) {
    RevealCheck r;
    r.why = why;
    return r;
}

bool inside(const QString& root, const QString& path) {
    if (path == root) return true;
    const QString prefix = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
    return path.startsWith(prefix);
}

}  // namespace

RevealCheck check_reveal(const QString& session_root, const QString& path, RevealWhat what) {
    if (path.isEmpty()) return refuse(QStringLiteral("There is no path to open."));
    if (!QDir::isAbsolutePath(path)) return refuse(QStringLiteral("The path is not absolute."));
    // A parent step is refused as written, not only after it resolves.
    if (path.split(QLatin1Char('/')).contains(QStringLiteral(".."))) {
        return refuse(QStringLiteral("The path goes up out of its folder."));
    }
    if (session_root.isEmpty()) {
        return refuse(QStringLiteral("The session folder is not known, so the path cannot be checked."));
    }
    const QFileInfo info(path);
    if (!info.exists()) return refuse(QStringLiteral("The path does not exist."));
    if (what == RevealWhat::Folder && !info.isDir()) return refuse(QStringLiteral("The path is not a folder."));
    if (what == RevealWhat::File && !info.isFile()) return refuse(QStringLiteral("The path is not a file."));
    const QString root = QFileInfo(session_root).canonicalFilePath();
    const QString real = info.canonicalFilePath();
    if (root.isEmpty() || real.isEmpty() || !inside(root, real)) {
        return refuse(QStringLiteral("The path is outside the session folder."));
    }
    RevealCheck ok;
    ok.ok = true;
    ok.path = real;
    return ok;
}

bool open_folder_in_file_manager(const QString& canonical_folder) {
    return QDesktopServices::openUrl(QUrl::fromLocalFile(canonical_folder));
}

bool show_file_in_file_manager(const QString& canonical_file) {
#ifdef SONORA_UI_HAS_DBUS
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || bus.interface() == nullptr) return false;
    const QString service = QStringLiteral("org.freedesktop.FileManager1");
    if (!bus.interface()->isServiceRegistered(service).value() &&
        !bus.interface()->activatableServiceNames().value().contains(service)) {
        return false;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(
        service, QStringLiteral("/org/freedesktop/FileManager1"), service, QStringLiteral("ShowItems"));
    call.setArguments({QStringList{QUrl::fromLocalFile(canonical_file).toString()}, QString()});
    return bus.send(call);
#else
    Q_UNUSED(canonical_file);
    return false;
#endif
}

}  // namespace sonora::ui
