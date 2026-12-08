// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply, its reply and the held notice.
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
    api::TuneSpec out;
    for (const EditNote& n : notes_) {
        if (changes_sound(n.tune)) out.notes.push_back(n.tune);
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
    const api::TuneSpec edits = spec();
    if (edits.notes.empty()) {
        return refuse(why, "pitch: nothing to change. To hear the take again after an Apply, "
                           "use Undo");
    }
    std::string reason;
    // Count, order and ranges, before anything leaves the interface.
    if (!api::validate_tune_spec(edits, reason)) return refuse(why, reason);
    if (api::format_tune_param(edits).size() > api::kMaxTuneParamChars) {
        return refuse(why, "tune: the note list is too long; apply a shorter selection");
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
    close_gestures();
    status_ = "Tuning " + std::to_string(edits.notes.size()) +
              (edits.notes.size() == 1 ? " note" : " notes") + " of " + region_.name + "...";
    return true;
}

void PitchEditorModel::on_reply(uint64_t seq, bool ok, const std::string& message) {
    if (seq == 0 || seq != pending_seq_) return;
    pending_seq_ = 0;
    if (ok) {
        forget_history();
        status_ = "Applied. Press Play to hear it; Undo brings the take back";
        return;
    }
    status_.clear();
    notice_ = "pitch: not applied: " +
              (message.empty() ? std::string("the engine refused without a reason") : message);
}

}  // namespace sonora::ui_pitch
