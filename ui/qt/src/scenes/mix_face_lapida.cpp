// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate SN-LAPIDA
// (plugins/native/finisher_track; FaceplateRack, plugin_face_racks_rest.cpp).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-lapida");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "finisher_track"); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
