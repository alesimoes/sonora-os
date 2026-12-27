// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply, its reply and the held notice.
#include <algorithm>
#include <string>

#include "sonora/ui_pitch/pitch_editor_model.h"

namespace sonora::ui_pitch {

bool PitchEditorModel::refuse(std::string& why, const std::string& text) {
    why = text;
    notice_ = text;
    return false;
}

bool PitchEditorModel::editable(std::string& why) {
    if (!open_) return refuse(why, "pitch: open a region's notes first");
    if (pending_seq_ != 0) {
        return refuse(why, "pitch: the last edit is still being rendered; wait for it");
    }
    return true;
}

api::TuneSpec PitchEditorModel::spec() const {
    // A moved note's neighbours are listed too, unedited or not: a listed note
    // is held in its place, an unlisted one would stretch with the gap.
    std::vector<char> listed(notes_.size(), 0);
    for (std::size_t i = 0; i < notes_.size(); ++i) {
        if (changes_sound(notes_[i].tune)) listed[i] = 1;
        if (!api::tune_moved(notes_[i].tune)) continue;
        if (i > 0) listed[i - 1] = 1;
        if (i + 1 < notes_.size()) listed[i + 1] = 1;
    }
    api::TuneSpec out;
    for (std::size_t i = 0; i < notes_.size(); ++i) {
        if (listed[i]) out.notes.push_back(notes_[i].tune);
    }
    return out;
}

bool PitchEditorModel::apply(std::string& why) {
    if (!capability_.available) {
        return refuse(why, capability_.reason.empty()
                               ? "pitch: the engine has not said it can save a tuned vocal"
                               : capability_.reason);
    }
    if (!editable(why)) return false;
    api::TuneSpec edits = spec();
    // As sung again over a tuned copy: one untouched note renders the take's
    // own samples.
    if (edits.notes.empty() && rendered_ && !notes_.empty()) {
        edits.notes.push_back(untouched_tune(std::size_t(notes_[0].tune.start),
                                             std::size_t(notes_[0].tune.end)));
    }
    if (edits.notes.empty()) {
        return refuse(why, "pitch: nothing to change. To hear the take again after an Apply, "
                           "use Undo");
    }
    const bool moves = std::any_of(edits.notes.begin(), edits.notes.end(), api::tune_moved);
    if (moves && !can_time(why)) return false;
    std::string reason;
    // Count, order and ranges, before anything leaves the interface.
    if (!api::validate_tune_spec(edits, reason)) return refuse(why, reason);
    if (api::format_tune_param(edits).size() > api::kMaxTuneParamChars) {
        return refuse(why, "tune: the note list is too long; split the region and tune each part");
    }
    target();
    if (!preview_problem_.empty()) return refuse(why, preview_problem_);
    if (sink_ == nullptr) {
        return refuse(why, "pitch: no engine to render the edit; nothing was changed");
    }
    const std::string argument =
        tune_edit_argument(region_.id, region_.position, region_.length, edits);
    const uint64_t seq = sink_->send(kSampleEditCommand, argument, reason);
    if (seq == 0) return refuse(why, reason.empty() ? "pitch: the edit could not be sent" : reason);
    last_argument_ = argument;
    pending_seq_ = seq;
    lost_seq_ = 0;
    proposals_.clear();
    close_gestures();
    status_ = "Rendering " + std::to_string(edits.notes.size()) +
              (edits.notes.size() == 1 ? " note" : " notes") + " of " + region_.name + "...";
    return true;
}

void PitchEditorModel::on_reply(uint64_t seq, bool ok, const std::string& message) {
    if (seq == 0 || (seq != pending_seq_ && seq != lost_seq_)) return;
    if (seq == lost_seq_) notice_.clear();  // it was only slow
    if (seq == pending_seq_) pending_seq_ = 0;
    lost_seq_ = 0;
    if (ok) {
        rendered_ = true;
        forget_history();
        status_ = "Applied. Press Play to hear it; Undo brings the take back";
        return;
    }
    status_.clear();
    notice_ = "pitch: not applied: " +
              (message.empty() ? std::string("the engine refused without a reason") : message);
}

void PitchEditorModel::engine_lost() {
    if (pending_seq_ == 0) return;
    lost_seq_ = pending_seq_;
    pending_seq_ = 0;
    status_.clear();
    notice_ = "pitch: the engine stopped answering before the edit was rendered. Your take is as it "
              "was and the note edits are still here; Apply again when the engine is back";
}

}  // namespace sonora::ui_pitch
