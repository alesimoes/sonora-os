// SPDX-License-Identifier: GPL-3.0-or-later
//
// The New Tracks dialog with the Input chooser open on its stereo row
// (ADR-0262): the shared InputPicker lists the pairs and Auto.
#include <QQuickItem>
#include <QVariantList>
#include <QVariantMap>

#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

QVariantMap row(const char* count, bool stereo, const char* name, int input) {
    return QVariantMap{{QStringLiteral("count"), QString::fromLatin1(count)},
                       {QStringLiteral("stereo"), stereo},
                       {QStringLiteral("aux"), false},
                       {QStringLiteral("output"), QStringLiteral("master")},
                       {QStringLiteral("name"), QString::fromLatin1(name)},
                       {QStringLiteral("input"), input}};
}

const ShotRegistrar input{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-new-tracks-input");
    s.take = false;
    s.apply = [](ShotContext& c) {
        c.model.invoke(QStringLiteral("track.select"), c.track);
        c.model.invoke(QStringLiteral("track.new"), -1);
        auto* panel = c.view.rootObject()->findChild<QQuickItem*>(QStringLiteral("newTracksPanel"));
        if (panel == nullptr) return;
        panel->setProperty("rows", QVariantList{row("5", false, "Tom", -1), row("2", true, "Overhead", 6)});
        QMetaObject::invokeMethod(panel, "openInputsAt", Q_ARG(QVariant, 1));
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
