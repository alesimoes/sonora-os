// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Tonal Trim's faceplate in Match mode: its own controls stand where the
// adaptive ones did (mix-face-ajuste is the Adaptive picture).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-ajuste-match");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) {
        // The demo engine has no such parameter to turn, so the entry stands
        // in Match by default.
        api::PluginInfo native = *facecat::real_entry("tonaltrim");
        for (api::PluginParam& p : native.params)
            if (p.key == "mode") p.default_value = 1.0f;
        show_faceplate(c, native, [](double t) {
            api::PluginTelemetry f = dynamics_frame(t);
            f.meter_mask = 0b11;
            f.meters.erase(f.meters.begin());
            return f;
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
