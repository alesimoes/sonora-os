// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window with notifications: held warnings as toasts in the
// bottom-right corner (one repeated, shown once with its count), an info
// toast from the status line, and the bell's popover open under the
// toolbar listing them.
#include <QQuickItem>
#include <QQuickView>

#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-notifications");
    s.take = false;
    s.apply = [](ShotContext& c) {
        const QString plugin = QStringLiteral(
            "Plugin \"Tape Echo\" on Gtr L did not load: its file is missing. The slot is kept, "
            "bypassed.");
        c.model.addNotice(plugin);
        c.model.addNotice(plugin);
        c.model.addNotice(QStringLiteral(
            "Key map refused \"studio.json\": it binds \"edit.frobnicate\", which is not a command."));
        c.model.say(QStringLiteral("Saved \"Demo Session\""));
        if (QQuickItem* center =
                c.view.rootObject()->findChild<QQuickItem*>(QStringLiteral("notificationCenter")))
            center->setVisible(true);
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
