// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window with every track at medium height, set by the command:
// the plain row, with the height button on the chips row (ADR-0106).
#include "track_height_scene.h"

namespace sonora::ui {
namespace {
const ShotRegistrar registrar{[] { return track_height_scene("medium"); }()};
}  // namespace
}  // namespace sonora::ui
