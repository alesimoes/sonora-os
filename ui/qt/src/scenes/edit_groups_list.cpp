// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pro Tools' Groups list at the left of the Edit window: "Drums" coloured
// and fed to a new aux by sends, "Overheads" suspended, "Guitars" routed to a
// submix bus, and three tracks picked by Ctrl-click on their names, not one
// run, highlighted in the headers.
#include <QString>
#include <cstdio>
#include <string>

#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

bool step(bool ok, const std::string& why, const char* what) {
    if (!ok) std::fprintf(stderr, "sonora-ui: groups list scene: %s: %s\n", what, why.c_str());
    return ok;
}

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-groups-list");
    s.take = false;
    s.apply = [](ShotContext& c0) {
        when_open(c0, [](ShotContext& c) {
            EditController& e = c.session.controller();
            constexpr std::uint8_t kBoth = model::kGroupVolume | model::kGroupMute |
                                           model::kGroupSolo | model::kGroupArm |
                                           model::kGroupEdit | model::kGroupSelection;
            std::string why;
            if (c.session.trackCount() < 13) return;
            if (!step(e.group_track_list({0, 1, 2, 3}, "Drums", kBoth, 4, why), why, "Drums")) return;
            if (!step(e.group_track_list({6, 7}, "Overheads", model::kGroupVolume, -1, why), why, "Overheads"))
                return;
            if (!step(e.group_track_list({10, 11}, "Guitars", kBoth, 10, why), why, "Guitars")) return;
            if (!step(e.set_group_active(1, false, why), why, "Overheads off")) return;
            if (!step(e.route_group(0, false, why), why, "Drums send")) return;
            if (!step(e.route_group(2, true, why), why, "Guitars submix")) return;
            c.session.clickTrack(4, 0);
            c.session.clickTrack(8, Qt::ControlModifier);
            c.session.clickTrack(12, Qt::ControlModifier);
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
