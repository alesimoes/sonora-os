// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Out chooser on a Mix strip (ADR-0265), in Pro Tools' sections: Output
// (the device's outputs by number, mono then stereo, scrolling), Bus and
// Main (the Master). Two
// tracks are routed already: one to Out 8, one to Out 1-2.
#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-out-hardware");
    s.window = QStringLiteral("mix");
    s.take = false;
    s.apply = [](ShotContext& c) {
        when_open(c, [](ShotContext& c) {
            std::string why;
            c.sends.controller().route_hardware(0, 7, 1, why);
            c.sends.controller().route_hardware(1, 0, 2, why);
            c.sends.controller().new_bus(why);
            c.sends.controller().new_bus(why);
            c.sends.deviceChanged();
            c.sends.openOutputChooser(2);
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
