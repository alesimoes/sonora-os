// SPDX-License-Identifier: GPL-3.0-or-later
//
// Opening, the key and the drag. Selection is in pitch_selection.cpp, undo in
// pitch_history.cpp, the inspector's edits in pitch_note_edits.cpp, Apply and its reply in pitch_apply.cpp.
#include "sonora/ui_pitch/pitch_editor_model.h"

#include <algorithm>
#include <cmath>

namespace sonora::ui_pitch {

PitchEditorModel::PitchEditorModel(PitchCommandSink* sink)
    : sink_(sink), target_fn_(pitch::target_contour) {}

void PitchEditorModel::reset_session() {
    open_ = false;
    region_ = PitchRegion{};
    analysis_ = pitch::VoiceAnalysis{};
    notes_.clear();
    selection_.clear();
    drag_index_ = -1;
    drag_notes_.clear();
    proposals_.clear();
    timing_amount_ = 100.0;
    rendered_ = false;
    lost_seq_ = 0;
    forget_history();
    snap_mode_ = SnapMode::Scale;
    key_ = 0;
    scale_ = pitch::Scale::Chromatic;
    key_note_.clear();
    amount_ = 100.0;
    pending_seq_ = 0;
    last_argument_.clear();
    notice_.clear();
    status_.clear();
    preview_problem_.clear();
    changed();
}

void PitchEditorModel::analysing(const PitchRegion& region) {
    reset_session();
    region_ = region;
    status_ = "Listening to " + region.name + "...";
}

void PitchEditorModel::fail(const std::string& why) {
    status_.clear();
    notice_ = why;
}

bool PitchEditorModel::open(const PitchRegion& region, pitch::VoiceAnalysis analysis,
                            const std::vector<api::TuneNote>& saved, std::string& why) {
    reset_session();
    region_ = region;
    if (analysis.notes.empty()) {
        return refuse(why, "pitch: no sung notes were found in " + region.name);
    }
    const std::size_t length = analysis.contour.length;
    for (const pitch::VoiceNote& n : analysis.notes) {
        if (n.start >= n.end || n.end > length) {
            return refuse(why, "pitch: a note lies outside the audio of " + region.name);
        }
    }
    for (const api::TuneNote& n : saved) {
        if (n.end > length) {
            return refuse(why, "pitch: the saved edit of " + region.name +
                                   " runs past its original audio");
        }
    }
    analysis_ = std::move(analysis);
    choose_key(analysis_.key);
    notes_ = edit_notes(analysis_, saved, key_, scale_);
    open_ = true;
    rendered_ = !saved.empty();
    status_ = std::to_string(notes_.size()) + (notes_.size() == 1 ? " note" : " notes") + " in " +
              region.name;
    return true;
}

void PitchEditorModel::choose_key(const pitch::KeyEstimate& estimate) {
    const int percent = int(std::lround(100.0 * estimate.confidence));
    const bool sure = estimate.from_session || estimate.confidence >= pitch::kKeyConfidenceMin;
    if (!sure) {
        key_ = 0;
        scale_ = pitch::Scale::Chromatic;
        key_note_ = "Key not clear (" + std::to_string(percent) +
                    " %): correcting to the nearest semitone";
        return;
    }
    key_ = ((estimate.tonic % 12) + 12) % 12;
    scale_ = estimate.minor ? pitch::Scale::NaturalMinor : pitch::Scale::Major;
    key_note_ = estimate.from_session ? std::string("From the session key")
                                      : "Heard in the take, " + std::to_string(percent) + " % sure";
}

bool PitchEditorModel::set_key(int key, std::string& why) {
    if (key < 0 || key > 11) return refuse(why, "pitch: the key is a pitch class from C to B");
    key_ = key;
    key_note_ = "Chosen by you";
    retarget_unplaced();
    return true;
}

bool PitchEditorModel::use_found_key(std::string& why) {
    if (!open_) return refuse(why, "pitch: open a region's notes first");
    choose_key(analysis_.key);
    retarget_unplaced();
    return true;
}

void PitchEditorModel::set_scale(pitch::Scale scale) {
    scale_ = scale;
    key_note_ = "Chosen by you";
    retarget_unplaced();
}

// A note nobody has placed aims at the key in force, so Centre follows it.
void PitchEditorModel::retarget_unplaced() {
    for (EditNote& n : notes_) {
        if (n.placed) continue;
        n.tune.target_cents =
            std::clamp(int(std::lround(nearest_degree(n.sung_cents, key_, scale_))),
                       int(api::kTuneTargetMin), int(api::kTuneTargetMax));
    }
    changed();
}

bool PitchEditorModel::edited() const {
    return std::any_of(notes_.begin(), notes_.end(),
                       [](const EditNote& n) { return changes_sound(n.tune); });
}

bool PitchEditorModel::begin_drag(int index, std::string& why) {
    if (!editable(why)) return false;
    if (index < 0 || index >= int(notes_.size())) {
        return refuse(why, "pitch: there is no note there to drag");
    }
    end_drag();
    if (selection_.contains(index)) {
        selection_.add(index);
    } else {
        selection_.only(index);
    }
    drag_origins_.clear();
    for (const int i : selection_.indices()) {
        drag_origins_.emplace_back(i, sounding_cents(notes_[std::size_t(i)]));
    }
    drag_index_ = index;
    drag_notes_ = notes_;
    begin_gesture();
    return true;
}

bool PitchEditorModel::drag_to(double delta_cents, std::string& why) {
    if (drag_index_ < 0) return refuse(why, "pitch: press on a note to drag it");
    if (!std::isfinite(delta_cents)) return refuse(why, "pitch: the drag is not a number of cents");
    // A press that never moved is a selection, not an edit.
    if (delta_cents == 0.0) return true;
    double grabbed = 0.0;
    for (const auto& [i, origin] : drag_origins_) {
        if (i == drag_index_) grabbed = origin;
    }
    // One shift for all, no further than the least movable note can go.
    double shift = snapped(grabbed + delta_cents) - grabbed;
    for (const auto& [i, origin] : drag_origins_) {
        const auto [lo, hi] = reach(notes_[std::size_t(i)]);
        shift = std::clamp(shift, std::min(0.0, lo - origin), std::max(0.0, hi - origin));
    }
    for (const auto& [i, origin] : drag_origins_) place(notes_[std::size_t(i)], origin + shift);
    return true;
}

// Puts the note on `target_cents`, never further from what was sung than the
// render can reach.
void PitchEditorModel::place(EditNote& n, double target_cents) {
    const auto [lo, hi] = reach(n);
    n.tune.target_cents = int(std::lround(std::clamp(target_cents, lo, hi)));
    n.tune.correction_pct = 100;
    n.placed = true;
    changed();
}

double PitchEditorModel::snapped(double cents) const {
    switch (snap_mode_) {
        case SnapMode::Off: return std::round(cents);
        case SnapMode::Semitone: return 100.0 * std::round(cents / 100.0);
        case SnapMode::Scale: return nearest_degree(cents, key_, scale_);
    }
    return cents;
}

bool PitchEditorModel::set_amount(double percent, std::string& why) {
    if (!(percent >= 0.0 && percent <= 100.0)) {
        return refuse(why, "pitch: the correction amount is 0 to 100 percent");
    }
    amount_ = percent;
    return true;
}

void PitchEditorModel::refresh_preview() const {
    if (!target_stale_) return;
    target_stale_ = false;
    target_ok_ = false;
    preview_problem_.clear();
    time_map_ = pitch::TimeMap();
    const api::TuneSpec edits = spec();
    if (!open_ || edits.notes.empty() || !target_fn_) return;
    const uint64_t length = analysis_.contour.length;
    std::string why;
    pitch::TargetContour out;
    if (!pitch::time_map(edits, analysis_.contour.rate, length, 0, length, time_map_, why) ||
        !target_fn_(analysis_, edits, out, why)) {
        preview_problem_ = why;
        return;
    }
    target_ = std::move(out);
    target_ok_ = true;
}

const pitch::TargetContour* PitchEditorModel::target() const {
    refresh_preview();
    return target_ok_ ? &target_ : nullptr;
}

const std::string& PitchEditorModel::preview_problem() const {
    refresh_preview();
    return preview_problem_;
}

const pitch::TimeMap& PitchEditorModel::time_map() const {
    refresh_preview();
    return time_map_;
}

}  // namespace sonora::ui_pitch
