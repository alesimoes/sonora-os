// SPDX-License-Identifier: GPL-3.0-or-later
//
// File > Import > Session... under the kiosk, or with no desktop portal: the
// simple browser the panel draws itself, before any file is chosen, with the
// formats line saying which readers this build has. (With a portal the
// system's own dialog opens instead, and is not ours to photograph.)
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QQuickItem>

#include "foreign_import_model.h"
#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

void touch(const QString& path) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write("x");
}

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-import-session-browser");
    s.take = false;
    s.apply = [](ShotContext& c) {
        QDir dir(QDir::temp().filePath(QStringLiteral("sonora-scene-import-browser")));
        dir.removeRecursively();
        const QString usb = dir.path() + QStringLiteral("/Sessions/From the studio");
        c.session.setSessionsDir(dir.path() + QStringLiteral("/Sessions"));
        c.session.setNativeFileDialogAllowed(false);
        for (const char* f : {"Strings overdub.ptx", "Album 1 mix.aaf", "Film reel 3.omf", "Click and pad.mid"})
            touch(usb + QLatin1Char('/') + QLatin1String(f));
        if (QQuickItem* panel = c.view.rootObject()->findChild<QQuickItem*>(QStringLiteral("foreignImportPanel")))
            QMetaObject::invokeMethod(panel, "show");
        static_cast<ForeignImportModel*>(c.session.foreignImporter())->open(usb);
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
