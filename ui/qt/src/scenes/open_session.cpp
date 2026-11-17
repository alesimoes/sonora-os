// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Open / start dashboard: five saved sessions newest first with their
// rate, track count and date; one names audio that is gone (a caution chip),
// one cannot be read (an alarm chip), and the second row is selected.
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QQuickItem>
#include <cstdio>
#include <string>

#include "screenshot_scene.h"
#include "session_files.h"
#include "sonora/model/session_file.h"
#include "timeline_document.h"

namespace sonora::ui {
namespace {

void write_session(const QString& dir, const QString& name, uint32_t rate, uint32_t tracks,
                   bool missing_audio, const QDateTime& when) {
    model::Snapshot s = make_empty_session(tracks, rate);
    s.settings.name = name.toStdString();
    if (missing_audio) {
        model::Source src;
        src.id = s.next_id++;
        src.path = "Audio Files/Lead Vox_01.wav";
        src.length = 480000;
        auto pool = std::make_shared<model::SourcePool>();
        pool->sources.push_back(src);
        s.sources = pool;
    }
    std::string bytes, error;
    if (!model::serialize(s, model::WriteInfo{}, bytes, error)) {
        std::fprintf(stderr, "sonora-ui: scene: session %s: %s\n", qPrintable(name), error.c_str());
        return;
    }
    const QString file = session_file_path(dir, name);
    QDir().mkpath(QFileInfo(file).absolutePath());
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(bytes.data(), static_cast<qint64>(bytes.size()));
    f.flush();
    // A fixed date, so the picture does not change with the day it is shot.
    f.setFileTime(when, QFileDevice::FileModificationTime);
}

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("open-session");
    s.take = false;
    s.apply = [](ShotContext& c) {
        QDir dir(QDir::temp().filePath(QStringLiteral("sonora-scene-open")));
        dir.removeRecursively();
        QDir().mkpath(dir.path());
        const QDate day(2026, 11, 14);
        write_session(dir.path(), QStringLiteral("Band Tracking Nov 14"), 48000, 24, false,
                      QDateTime(day, QTime(22, 15)));
        write_session(dir.path(), QStringLiteral("Lead Vocals Pickup"), 48000, 6, true,
                      QDateTime(day.addDays(-1), QTime(18, 40)));
        write_session(dir.path(), QStringLiteral("Podcast Ep 12"), 44100, 4, false,
                      QDateTime(day.addDays(-6), QTime(9, 5)));
        write_session(dir.path(), QStringLiteral("String Quartet"), 96000, 12, false,
                      QDateTime(day.addDays(-19), QTime(14, 30)));
        const QString broken = session_file_path(dir.path(), QStringLiteral("Old Demo"));
        QDir().mkpath(QFileInfo(broken).absolutePath());
        QFile bf(broken);
        if (bf.open(QIODevice::WriteOnly)) {
            bf.write("not a session");
            bf.flush();
            bf.setFileTime(QDateTime(day.addDays(-60), QTime(11, 0)), QFileDevice::FileModificationTime);
            bf.close();
        }
        c.session.setSessionsDir(dir.path());
        QQuickItem* root = c.view.rootObject();
        auto* panel = root->findChild<QQuickItem*>(QStringLiteral("openPanel"));
        if (panel == nullptr) return;
        QMetaObject::invokeMethod(panel, "show");
        if (auto* list = panel->property("list").value<QQuickItem*>()) list->setProperty("currentIndex", 1);
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
