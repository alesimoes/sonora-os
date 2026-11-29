// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate SN-Caixa
// (plugins/native/cab; FaceplateRack, plugin_face_racks.cpp).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-caixa");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "cab"); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
