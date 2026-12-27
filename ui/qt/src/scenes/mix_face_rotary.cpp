// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate of AS Rotary
// (plugins/native/rotary; FaceplateRack, plugin_face_racks_more.cpp).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-rotary");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "rotary"); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
