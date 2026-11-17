// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit track headers' Out button on device outputs (ADR-0273): compact
// labels "8" and "1-2" beside the arrow, and a track saved on Out 16, which
// the demo's 10-output device lacks, reading "16 (missing)" with its notice.
// The Out chooser is open on a fourth track: Output, Bus and Main sections.
#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-out-hardware");
    s.take = false;
    s.apply = [](ShotContext& c) {
        when_open(c, [](ShotContext& c) {
            std::string why;
            c.sends.controller().route_hardware(0, 7, 1, why);
            c.sends.controller().route_hardware(1, 0, 2, why);
            c.sends.controller().route_hardware(2, 15, 1, why);
            c.sends.controller().new_bus(why);
            c.sends.controller().new_bus(why);
            c.sends.deviceChanged();
            c.sends.openOutputChooser(3);
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
