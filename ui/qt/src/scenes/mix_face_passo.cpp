// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate SN-PASSO
// (plugins/native/utility; FaceplateRack, plugin_face_racks.cpp + plugin_face_racks_more.cpp).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-passo");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "utility"); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
