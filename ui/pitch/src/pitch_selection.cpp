// SPDX-License-Identifier: GPL-3.0-or-later
//
// Selecting notes, and what the selected ones have in common.
#include <algorithm>

#include "sonora/ui_pitch/pitch_editor_model.h"

namespace sonora::ui_pitch {

bool PitchEditorModel::select(int index) {
    if (index < -1 || index >= int(notes_.size())) return false;
    selection_.only(index);
    return true;
}

bool PitchEditorModel::toggle_selected(int index) {
    if (index < 0 || index >= int(notes_.size())) return false;
    selection_.toggle(index);
    return true;
}

bool PitchEditorModel::extend_selection(int index) {
    if (index < 0 || index >= int(notes_.size())) return false;
    selection_.extend(index);
    return true;
}

void PitchEditorModel::select_many(const std::vector<int>& indices, const NoteSelection& base) {
    // `base` was taken when the box began; the notes may be fewer since.
    const auto exists = [this](int i) { return i >= 0 && i < int(notes_.size()); };
    selection_.clear();
    if (exists(base.primary())) selection_.add(base.primary());
    for (const int i : base.indices()) {
        if (exists(i)) selection_.include(i);
    }
    for (const int i : indices) {
        if (exists(i)) selection_.include(i);
    }
}

bool PitchEditorModel::select_all(std::string& why) {
    if (!open_) return refuse(why, "pitch: open a region's notes first");
    for (int i = 0; i < int(notes_.size()); ++i) selection_.include(i);
    return true;
}

bool PitchEditorModel::mixed(NoteField field) const {
    if (selection_.size() < 2) return false;
    const double first = field_value(notes_[std::size_t(selection_.primary())].tune, field);
    return std::any_of(selection_.indices().begin(), selection_.indices().end(), [&](int i) {
        return field_value(notes_[std::size_t(i)].tune, field) != first;
    });
}

std::size_t PitchEditorModel::with_added_vibrato() const {
    return std::size_t(
        std::count_if(selection_.indices().begin(), selection_.indices().end(), [&](int i) {
            return notes_[std::size_t(i)].tune.vibrato_rate_hz > 0.0;
        }));
}

}  // namespace sonora::ui_pitch
