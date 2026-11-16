// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the kick's compressor's panel open and live: sections,
// the transfer curve with its level dot and threshold handle, the gain
// reduction bar and its four-second history, and the levels (ADR-0057,
// ADR-0272). The demo's catalog has the compressor's threshold as a 0..1
// knob; the scene gives it the dB range the real one has.
#include "telemetry_scene.h"

namespace sonora::ui {
namespace {

float transfer(double x, double thr, double ratio, double knee) {
    if (2.0 * (x - thr) < -knee) return static_cast<float>(x);
    if (2.0 * std::fabs(x - thr) <= knee) {
        const double d = x - thr + knee / 2.0;
        return static_cast<float>(x + (1.0 / ratio - 1.0) * d * d / (2.0 * knee));
    }
    return static_cast<float>(thr + (x - thr) / ratio);
}

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-panel-dynamics");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) {
        when_open(c, [](ShotContext& open) {
            api::PluginCatalog cat;
            cat.plugins = open.inserts.controller().plugins();
            for (api::PluginInfo& p : cat.plugins) {
                if (p.name != "Fake Compressor") continue;
                p.params[0].min = -60.0f;
                p.params[0].max = 0.0f;
                p.params[0].default_value = -24.0f;
            }
            open.inserts.onCatalog(cat);
            // The demo's insert holds a 0..1 value; put the threshold where
            // a compressor's would be.
            const ShotContext ctx = open;
            QTimer::singleShot(200, &ctx.view, [ctx]() {
                const SlotView v = ctx.inserts.controller().slot(0, 0);
                std::string why;
                // Left as a gesture in progress: the fake engine's own 0..1 range
                // would refuse it as a recorded value.
                if (v.present) ctx.inserts.controller().param_set(v.insert, "0", -24.0f, why);
            });
        });
        show_plugin_panel(c, 0, 0, -1, [](double t) {
            api::PluginTelemetry f;
            f.meter_mask = 0b111;
            const float gr = std::max(0.0f, wander(t, 5.5f, 2.6, 2.1));
            const float in = wander(t, -13.0, 3.0, 1.3);
            f.meters = {gr, in, in - gr + 2.0f};
            std::vector<float> curve(128);
            for (std::size_t i = 0; i < curve.size(); ++i)
                curve[i] = transfer(-60.0 + 60.0 * static_cast<double>(i) / 127.0, -24.0, 4.0, 8.0);
            f.curves = {curve};
            for (int i = 0; i < 120; ++i)
                f.gr_history.push_back(std::max(0.0f, wander(t - (119 - i) / 30.0, 5.5f, 2.6, 2.1)));
            return f;
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
