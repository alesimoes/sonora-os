// SPDX-License-Identifier: GPL-3.0-or-later
//
// The editor's own undo and redo: the notes as they were before each step. A
// step is one call, or one gesture (a drag, a turn of a dial) however many
// calls it makes. A successful Apply empties both, so the next Undo is the
// session's.
#include <algorithm>

#include "sonora/ui_pitch/pitch_editor_model.h"

namespace sonora::ui_pitch {
namespace {

// Enough for a long sitting on one vocal without growing without end.
constexpr std::size_t kMaxSteps = 200;

}  // namespace

void PitchEditorModel::begin_gesture() {
    if (gesture_depth_++ == 0) before_ = {notes_, selection_};
}

void PitchEditorModel::end_gesture() {
    if (gesture_depth_ == 0 || --gesture_depth_ != 0) return;
    const bool same = before_.notes.size() == notes_.size() &&
                      std::equal(notes_.begin(), notes_.end(), before_.notes.begin(), same_note);
    if (same) return;
    redo_.clear();
    // Offered from where the notes were.
    proposals_.clear();
    history_.push_back(std::move(before_));
    if (history_.size() > kMaxSteps) history_.erase(history_.begin());
}

void PitchEditorModel::close_gestures() {
    drag_index_ = -1;
    if (gesture_depth_ == 0) return;
    gesture_depth_ = 1;
    end_gesture();
}

void PitchEditorModel::forget_history() {
    history_.clear();
    redo_.clear();
    gesture_depth_ = 0;
}

bool PitchEditorModel::undo_edit(std::string& why) {
    if (!editable(why)) return false;
    close_gestures();
    if (history_.empty()) return refuse(why, "pitch: there is no note edit to undo");
    proposals_.clear();
    redo_.push_back({notes_, selection_});
    notes_ = std::move(history_.back().notes);
    selection_ = std::move(history_.back().selection);
    history_.pop_back();
    // The key may have been changed since; unplaced notes follow it.
    retarget_unplaced();
    return true;
}

bool PitchEditorModel::redo_edit(std::string& why) {
    if (!editable(why)) return false;
    close_gestures();
    if (redo_.empty()) return refuse(why, "pitch: there is no note edit to redo");
    proposals_.clear();
    history_.push_back({notes_, selection_});
    notes_ = std::move(redo_.back().notes);
    selection_ = std::move(redo_.back().selection);
    redo_.pop_back();
    retarget_unplaced();
    return true;
}

}  // namespace sonora::ui_pitch
