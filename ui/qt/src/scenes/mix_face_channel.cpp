// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the faceplate of AS Channel
// (plugins/native/channel; FaceplateChannel).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-channel");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) {
        show_faceplate(c, facecat::channel(), [](double) {
            api::PluginTelemetry f;
            f.meter_mask = 0b1111;
            f.meters = {4.0f, 6.0f, -14.0f, -16.0f};
            return f;
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
