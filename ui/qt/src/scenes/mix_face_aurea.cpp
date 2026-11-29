// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the faceplate SN-Aurea (the
// passive program equalizer): no meter of its own, the levels beside it
// (FaceplateView, plugin_faceplate.h).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-aurea");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) {
        show_faceplate(c, facecat::passiveeq(), [](double t) {
            api::PluginTelemetry f;
            f.meter_mask = 0b11;
            const float in = wander(t, -16.0, 3.0, 1.2);
            f.meters = {in, in + 1.5f};
            return f;
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
