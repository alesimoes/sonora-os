// SPDX-License-Identifier: GPL-3.0-or-later
//
// File > Bounce Mix with its Bounce Source block (ADR-0263): Selected tracks,
// one file each, as MP3 at 192k CBR; and the same window on Main in real time,
// where the button reads "Bounce in real time".
#include <QQuickItem>
#include <QVariantList>

#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

QQuickItem* open(ShotContext& c) {
    c.model.invoke(QStringLiteral("window.bounce"), -1);
    return c.view.rootObject()->findChild<QQuickItem*>(QStringLiteral("bounceWindow"));
}

const ShotRegistrar tracks_registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("bounce-source");
    s.take = false;
    s.apply = [](ShotContext& c) {
        QQuickItem* win = open(c);
        if (win == nullptr) return;
        QMetaObject::invokeMethod(win, "setSource", Q_ARG(QVariant, QStringLiteral("tracks")));
        win->setProperty("tracksOn", QVariantList{0, 1, 2});
        QMetaObject::invokeMethod(win, "setEach", Q_ARG(QVariant, true));
        win->setProperty("file", QStringLiteral("mp3"));
        win->setProperty("mp3Kbps", 192);
    };
    return s;
}()};

const ShotRegistrar main_registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("bounce-source-main");
    s.take = false;
    s.apply = [](ShotContext& c) {
        QQuickItem* win = open(c);
        if (win == nullptr) return;
        win->setProperty("realTime", true);
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
