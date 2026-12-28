// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing AS Drum Trigger's faceplate,
// hits arriving on its strip: a loud one, a quiet one and leakage in turn.
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-drum-trigger");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) {
        show_faceplate(c, facecat::drumtrigger(), [](double t) {
            const int hit = static_cast<int>(t * 3.0);
            const int kind = hit % 5 == 4 ? 3 : hit % 3 == 2 ? 2 : 1;
            const float level = kind == 1 ? wander(t, -9.0, 4.0, 2.3) : wander(t, -32.0, 4.0, 1.7);
            api::PluginTelemetry f;
            f.meter_mask = 0xFF;
            // in, key, hit_level, hit_kind, hit_count, suggest_offset, suggest_polarity, out
            f.meters = {-12.0f, -60.0f, level, static_cast<float>(kind), static_cast<float>(hit), 0.4f, 0.0f, -10.0f};
            return f;
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
