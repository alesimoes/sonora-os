// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the faceplate AS-2A (the
// optical levelling amplifier on the owner's circuit): the VU reads gain
// reduction and the pilot lamp glows with it (FaceplateView, plugin_faceplate.h).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

// Programme: some reduction, the output level, and the lamp value the plug-in
// would publish (80 % rising to 100 % at 10 dB).
api::PluginTelemetry as2a_frame(double t) {
    api::PluginTelemetry f;
    f.meter_mask = 0b111;
    const float gr = std::max(0.0f, wander(t, 4.0, 2.4, 2.1));
    const float out = wander(t, -16.0, 3.0, 1.3);
    f.meters = {gr, out, 0.8f + 0.2f * std::min(1.0f, gr / 10.0f)};
    return f;
}

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-as2a");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_faceplate(c, facecat::as2a(), as2a_frame); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
