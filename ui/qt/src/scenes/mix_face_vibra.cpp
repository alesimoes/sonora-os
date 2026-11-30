// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate SN-VIBRA
// (plugins/native/tremolo; FaceplateRack, plugin_face_racks.cpp + plugin_face_racks_more.cpp).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-vibra");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "tremolo"); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
