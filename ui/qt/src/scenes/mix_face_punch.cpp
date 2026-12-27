// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate of AS Punch
// (plugins/native/punch; FaceplateRack, plugin_face_racks_more.cpp).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-punch");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "punch"); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
