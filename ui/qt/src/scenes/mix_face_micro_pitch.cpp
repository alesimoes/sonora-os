// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the faceplate of AS Micro Pitch
// (plugins/native/micro_pitch; FaceplateRack).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-micro-pitch");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_rack_faceplate(c, "micro_pitch"); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
