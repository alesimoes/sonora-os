// SPDX-License-Identifier: GPL-3.0-or-later
// Undo glue for the chord track: a snapshot per edit, kept apart from
// edit_controller.cpp.
#include "chord_track_model.h"

namespace sonora::ui {

void ChordTrackModel::push_undo() { undo_.push_back(track_); }

bool ChordTrackModel::undo() {
    if (undo_.empty()) return false;
    track_ = std::move(undo_.back());
    undo_.pop_back();
    return true;
}

}  // namespace sonora::ui
