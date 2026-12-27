// SPDX-License-Identifier: GPL-3.0-or-later
//
// The marked point (ADR-0387 section 7): where the operator last clicked in
// time. It outlives the selection, so a clip picked up afterwards can be
// dropped exactly on it. A clip in the hand is drawn to it: by its start, or
// by the point it was grabbed at.
#include <algorithm>
#include <cstdlib>

#include "edit_controller.h"
#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {
constexpr double kMagnetPx = 8.0;
}

Frames EditController::placed(Frames start) {
    drag_.caught = Drag::Caught::None;
    if (drag_free()) return std::max<Frames>(0, start);
    if (mark_ && mode_ != EditMode::Shuffle && mode_ != EditMode::Spot) {
        const auto reach = static_cast<Frames>(kMagnetPx * view_.fpp);
        const auto by_mark = [&](Frames f) { return std::llabs(f - *mark_) <= reach; };
        // A range drag holds the clip it was pressed on; what lands on the
        // mark is the range's own start.
        const Frames lead = drag_.range ? sel_.start - drag_.orig_start : 0;
        // What is already on the mark is being taken off it.
        if (by_mark(start + lead) && drag_.orig_start + lead != *mark_) {
            drag_.caught = Drag::Caught::Start;
            return *mark_ - lead;
        }
        // By the grab point outside Grid only, where the start belongs to the
        // grid; and not when the clip was grabbed at the mark itself.
        const Frames held = drag_.press_frame - drag_.orig_start;
        if (mode_ != EditMode::Grid && !by_mark(drag_.press_frame) && by_mark(start + held) &&
            *mark_ >= held) {
            drag_.caught = Drag::Caught::Grab;
            return *mark_ - held;
        }
    }
    return snapped(start);
}

}  // namespace sonora::ui
