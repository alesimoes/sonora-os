// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip's input trim and phase switch (TrackMix::input_stage, ADR-0387),
// written as the strip filters are: one SetMix each, no undo step. And the
// filter frequency the commands type.
#include "edit_controller.h"

namespace sonora::ui {

using namespace model;

bool EditController::set_input_stage(int index, const InputStage& stage, std::string& why) {
    TrackFilters checked;   // the same tracks have both, refused in the same words
    if (!track_filters(index, checked, why)) return false;
    const Snapshot& s = snapshot();
    TrackMix m = *s.mix.find(s.edit->tracks[static_cast<std::size_t>(index)]->id);
    const InputStage next = clamp_input_stage(stage);
    if (next == m.input_stage) return true;
    if (refuses_frozen(index, "changed", why)) return false;
    m.input_stage = next;
    return submit(SetMix{m}, why);
}

bool EditController::set_input_trim(int index, float db, std::string& why) {
    TrackFilters checked;
    if (!track_filters(index, checked, why)) return false;
    InputStage stage = input_stage(index);
    stage.trim_db = db;
    return set_input_stage(index, stage, why);
}

bool EditController::toggle_polarity(int index, std::string& why) {
    TrackFilters checked;
    if (!track_filters(index, checked, why)) return false;
    InputStage stage = input_stage(index);
    stage.invert = !stage.invert;
    return set_input_stage(index, stage, why);
}

InputStage EditController::input_stage(int index) const {
    const Snapshot& s = snapshot();
    if (index < 0 || index >= static_cast<int>(s.edit->tracks.size())) return {};
    const TrackMix* m = s.mix.find(s.edit->tracks[static_cast<std::size_t>(index)]->id);
    return m != nullptr ? m->input_stage : InputStage{};
}

bool EditController::set_filter_hz(int index, bool high_pass, float hz, std::string& why) {
    TrackFilters f;
    if (!track_filters(index, f, why)) return false;
    TrackFilter& one = high_pass ? f.hp : f.lp;
    one.freq_hz = hz;
    one.enabled = true;
    return set_track_filters(index, f, why);
}

}  // namespace sonora::ui
