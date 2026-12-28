// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the rack faceplate of AS Vocal
// Rider (plugins/native/vocal_rider; FaceplateRack, plugin_face_racks_more.cpp),
// its fader raised a few dB and riding.
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-vocal-rider");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "vocal_rider", {3.5f, -20.0f, 1.0f}); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
