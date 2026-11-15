// SPDX-License-Identifier: GPL-3.0-or-later
//
// File > Bounce Mix with Opus chosen (ADR-0182): the bitrate row at 192 kb/s
// in place of depth, rate and dither, over the demo's fake engine.
#include <QQuickItem>

#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("bounce-opus");
    s.take = false;
    s.apply = [](ShotContext& c) {
        c.model.invoke(QStringLiteral("window.bounce"), -1);
        QQuickItem* root = c.view.rootObject();
        if (auto* win = root->findChild<QQuickItem*>(QStringLiteral("bounceWindow"))) {
            win->setProperty("file", QStringLiteral("opus"));
            win->setProperty("kbps", 192);
        }
        if (auto* name = root->findChild<QQuickItem*>(QStringLiteral("bounceName"))) {
            name->setProperty("text", QStringLiteral("Final Mix (web)"));
        }
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
