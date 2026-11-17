// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's Aux Input strips (usability pass 1): the kind badge and
// name on the tinted band, the divider from the tracks. The first eight
// tracks are hidden so the returns are on screen at 1280 px.
#include <QMetaObject>
#include <QQuickItem>
#include <QVariant>

#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

QQuickItem* mix_window(QQuickItem* item) {
    if (item->property("hiddenIds").isValid()) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = mix_window(c)) return f;
    }
    return nullptr;
}

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-aux-strips");
    s.window = QStringLiteral("mix");
    s.take = false;
    s.apply = [](ShotContext& c) {
        QQuickItem* mix = mix_window(c.view.rootObject());
        if (mix == nullptr) return;
        for (int i = 0; i < 8; ++i)
            QMetaObject::invokeMethod(mix, "setStripHidden",
                                      Q_ARG(QVariant, QStringLiteral("t%1").arg(i)),
                                      Q_ARG(QVariant, true));
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
