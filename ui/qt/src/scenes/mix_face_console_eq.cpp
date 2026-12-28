// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the faceplate of AS Console EQ
// (plugins/native/console_eq; FaceplateConsoleEq).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-console-eq");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) {
        show_faceplate(c, facecat::console_eq(), [](double) {
            api::PluginTelemetry f;
            f.meter_mask = 0b11;
            f.meters = {-14.0f, -12.0f};
            return f;
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
