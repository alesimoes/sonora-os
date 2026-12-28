// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate of AS Root
// (plugins/native/root; FaceplateRack, plugin_face_racks_more.cpp).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-root");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "root", {82.0f, -24.0f}); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
