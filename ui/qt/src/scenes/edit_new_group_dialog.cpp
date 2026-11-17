// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pro Tools' Create Group dialog (Ctrl+G) over the Edit window, asked for on
// three tracks picked with Ctrl-click: name, Edit/Mix, the links and the
// colour the members will take.
#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-new-group-dialog");
    s.take = false;
    s.apply = [](ShotContext& c0) {
        when_open(c0, [](ShotContext& c) {
            c.session.clickTrack(0, 0);
            c.session.clickTrack(2, Qt::ControlModifier);
            c.session.clickTrack(3, Qt::ControlModifier);
            c.model.invoke(QStringLiteral("group.new"), -1);
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
