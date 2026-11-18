// SPDX-License-Identifier: GPL-3.0-or-later
//
// The New Tracks dialog with the drum session's rows (ADR-0274): five mono
// and two stereo audio tracks, a prefix, and one aux input; then the confirm
// Track > Delete asks when the track holds clips.
#include <QQuickItem>
#include <QVariantList>
#include <QVariantMap>

#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

QVariantMap row(const char* count, bool stereo, bool aux, const char* name, int input = -1) {
    return QVariantMap{{QStringLiteral("count"), QString::fromLatin1(count)},
                       {QStringLiteral("stereo"), stereo},
                       {QStringLiteral("aux"), aux},
                       {QStringLiteral("output"), QStringLiteral("master")},
                       {QStringLiteral("name"), QString::fromLatin1(name)},
                       {QStringLiteral("input"), input}};
}

const ShotRegistrar rows{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-new-tracks-rows");
    s.take = false;
    s.apply = [](ShotContext& c) {
        c.model.invoke(QStringLiteral("track.select"), c.track);
        c.model.invoke(QStringLiteral("track.new"), -1);
        auto* panel = c.view.rootObject()->findChild<QQuickItem*>(QStringLiteral("newTracksPanel"));
        if (panel == nullptr) return;
        panel->setProperty("rows", QVariantList{row("5", false, false, "Tom"), row("2", true, false, "Overhead", 6),
                                                row("1", false, true, "Drum Bus")});
    };
    return s;
}()};

const ShotRegistrar confirm{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-delete-tracks-confirm");
    s.take = false;
    s.apply = [](ShotContext& c) {
        c.model.invoke(QStringLiteral("track.select"), c.track);
        c.model.invoke(QStringLiteral("track.delete"), c.track);
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
