// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the trim panel open (ADR-0345): the trim faceplate
// over the generic sections, its applied and excess curves live.
#include "layout_panel_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-panel-trim");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) {
        show_layout_panel(c, api::testing::fake_trim_plugin(), [](double t) {
            api::PluginTelemetry f;
            // The fake plug-in's meters by slot: in, out, saturation (0..1), trim RMS.
            f.meter_mask = 0xF;
            f.meters = {wander(t, -14.0, 3.0, 1.2), wander(t, -13.0, 3.0, 1.2), 0.2f, 1.5f};
            std::vector<float> applied(24), excess(24);
            for (std::size_t i = 0; i < applied.size(); ++i) {
                const double x = static_cast<double>(i) / 23.0;
                applied[i] = static_cast<float>(3.0 * std::sin(x * 6.0 + t * 0.4));
                excess[i] = static_cast<float>(std::max(0.0, 1.5 * std::sin(x * 9.0)));
            }
            f.curves = {applied, excess};
            return f;
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
