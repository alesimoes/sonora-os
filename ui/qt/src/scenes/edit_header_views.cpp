// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit track header at Large height with the track list's Header chips
// on: the kind badges (a stereo track among the mono ones), the name on its
// own row, In and Out under it, and the mini fader, inserts and sends bands.
#include <QMetaObject>
#include <QQmlContext>
#include <QQuickView>
#include <QString>

#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

void show_views(ShotContext& c) {
    QObject* views = c.view.rootContext()->contextProperty(QStringLiteral("trackViews")).value<QObject*>();
    if (views == nullptr) return;
    for (int i = 0; i < 3; ++i) {
        QMetaObject::invokeMethod(views, "setHeightHeld", Q_ARG(int, i), Q_ARG(QString, QStringLiteral("large")));
    }
    for (const char* v : {"inserts", "sends", "fader"}) {
        QMetaObject::invokeMethod(views, "toggleHeaderView", Q_ARG(QString, QString::fromLatin1(v)));
    }
}

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-header-views");
    s.take = false;
    s.apply = [](ShotContext& c) {
        when_open(c, [](ShotContext& c) {
            c.model.invokeWith(QStringLiteral("track.new"), c.track, QStringLiteral("1:stereo:audio;Strings"));
            show_views(c);
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
