// SPDX-License-Identifier: GPL-3.0-or-later
//
// File > Import > Session... over the Edit window: the sessions folder with
// a Pro Tools session, an AAF, an OMF and a MIDI file, the .ptx chosen: the
// compact sheet with source, format, name and location. The second picture
// is a MIDI file converted and opened, with what came across and what
// was dropped.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QQuickItem>

#include "foreign_import_model.h"
#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

bool touch(const QString& path) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write("x") == 1;
}

// A real one-track Standard MIDI File with a note, a tempo, and a key
// signature and a lyric the importer reports as dropped.
QByteArray midi_file() {
    QByteArray t;
    t += QByteArray::fromHex("00ff510307a120");
    t += QByteArray::fromHex("00ff59020000");
    t += QByteArray::fromHex("00ff0505") + "Hello";
    t += QByteArray::fromHex("00903c64");
    t += QByteArray::fromHex("8360803c40");
    t += QByteArray::fromHex("00ff2f00");
    QByteArray out = QByteArray::fromHex("4d546864000000060000000101e0") + "MTrk";
    const int n = t.size();
    out += QByteArray::fromHex("000000") + QByteArray(1, static_cast<char>(n));
    return out + t;
}

// Returns the model with the panel showing the folder of files.
ForeignImportModel* prepare(ShotContext& c, const QString& from) {
    QDir dir(QDir::temp().filePath(QStringLiteral("sonora-scene-import-session")));
    dir.removeRecursively();
    const QString root = dir.path();
    c.session.setSessionsDir(root + QStringLiteral("/Sessions"));
    // The picture is of our sheet, never of whatever dialog this machine's portal draws.
    c.session.setNativeFileDialogAllowed(false);
    const QString usb = root + QStringLiteral("/Sessions/From the studio");
    for (const char* f : {"Strings overdub.ptx", "Album 1 mix.aaf", "Film reel 3.omf"})
        touch(usb + QLatin1Char('/') + QLatin1String(f));
    QFile mid(usb + QStringLiteral("/Click and pad.mid"));
    if (mid.open(QIODevice::WriteOnly)) mid.write(midi_file());
    auto* m = static_cast<ForeignImportModel*>(c.session.foreignImporter());
    if (QQuickItem* panel = c.view.rootObject()->findChild<QQuickItem*>(QStringLiteral("foreignImportPanel")))
        QMetaObject::invokeMethod(panel, "show");
    m->open(usb);
    m->choose(from.isEmpty() ? usb + QStringLiteral("/Strings overdub.ptx") : from);
    return m;
}

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-import-session");
    s.take = false;
    s.apply = [](ShotContext& c) { prepare(c, QString()); };
    return s;
}()};

const ShotRegistrar converted{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-import-session-done");
    s.take = false;
    s.apply = [](ShotContext& c) {
        when_open(c, [](ShotContext& cc) {
            ForeignImportModel* m = prepare(
                cc, QDir::temp().filePath(
                        QStringLiteral("sonora-scene-import-session/Sessions/From the studio/Click and pad.mid")));
            m->setDiscard(true);
            if (m->startImport()) m->finishNow();
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
