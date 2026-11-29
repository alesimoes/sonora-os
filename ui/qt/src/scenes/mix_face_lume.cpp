// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window with the insert panel showing the faceplate SN-Lume (the
// optical levelling amplifier), its meter reading gain reduction
// (FaceplateView, plugin_faceplate.h).
#include "faceplate_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-face-lume");
    s.window = QStringLiteral("mix");
    s.apply = [](ShotContext& c) { show_faceplate(c, facecat::opto(), dynamics_frame); };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
