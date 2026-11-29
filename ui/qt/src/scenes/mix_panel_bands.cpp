// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the banded (multiband) panel open: the crossover strip
// and one column per band, in place of the generic sections (ADR-0308).
#include "layout_panel_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-panel-bands");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) {
        const api::PluginInfo banded = api::testing::fake_band_plugin();
        const std::size_t meters = banded.meters.size();
        show_layout_panel(c, banded, [meters](double t) {
            api::PluginTelemetry f;
            // Every meter the plug-in declares, moving a little.
            for (std::size_t i = 0; i < meters; ++i) {
                f.meter_mask |= 1u << i;
                f.meters.push_back(std::max(0.0f, wander(t + static_cast<double>(i), 3.0, 2.0, 1.7)));
            }
            return f;
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
