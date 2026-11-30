// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate SN-CUME
// (plugins/native/mastering; FaceplateRack, plugin_face_racks_rest.cpp).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-cume");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "mastering"); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
