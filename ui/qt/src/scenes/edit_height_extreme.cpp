// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window with every track at extreme height: tall waveforms, and
// the header with its fader (ADR-0106).
#include "track_height_scene.h"

namespace sonora::ui {
namespace {
const ShotRegistrar registrar{[] { return track_height_scene("extreme"); }()};
}  // namespace
}  // namespace sonora::ui
