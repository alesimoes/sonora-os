// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate of AS
// Resonance (plugins/native/resonance; FaceplateRack, plugin_face_racks_more.cpp).
// The scene publishes no curve, so its window stands at NO DATA.
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-resonance");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "resonance"); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
