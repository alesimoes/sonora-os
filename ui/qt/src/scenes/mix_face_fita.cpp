// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the faceplate SN-FITA
// (plugins/native/tape; FaceplateRack, plugin_face_racks.cpp + plugin_face_racks_more.cpp).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-fita");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_faceplate(c, facecat::tape(), [](double t) {
        api::PluginTelemetry f = dynamics_frame(t);
        f.meter_mask = 0b11;
        f.meters.erase(f.meters.begin());
        return f;
    }); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
