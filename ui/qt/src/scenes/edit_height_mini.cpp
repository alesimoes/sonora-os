// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window with every track at mini height: one row a header, the
// name and R I S M, nothing cut (ADR-0106).
#include "track_height_scene.h"

namespace sonora::ui {
namespace {
const ShotRegistrar registrar{[] { return track_height_scene("mini"); }()};
}  // namespace
}  // namespace sonora::ui
