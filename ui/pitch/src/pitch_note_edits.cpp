// SPDX-License-Identifier: GPL-3.0-or-later
//
// What changes notes: Correct to key, the inspector's dials, added vibrato,
// split, join and reset.
#include <algorithm>
#include <cmath>

#include "sonora/ui_pitch/pitch_editor_model.h"

namespace sonora::ui_pitch {
namespace {

// The "natural" correction of ADR-0360 section 3.
constexpr int kNaturalDriftPct = 50;
// What Add vibrato starts from.
constexpr double kVibratoRateHz = 5.5;
constexpr int kVibratoDepthCents = 30;
constexpr int kVibratoDelayMs = 250;
constexpr int kVibratoAttackMs = 300;
constexpr double kMinVibratoRateHz = 0.5;

// Shortest part a split may leave, and the widest silence Join bridges.
constexpr double kMinSplitSeconds = 0.02;
constexpr double kMaxJoinGapSeconds = 0.2;

int whole(double v, int lo, int hi) { return std::clamp(int(std::lround(v)), lo, hi); }

void set_field(api::TuneNote& t, NoteField field, double v) {
    switch (field) {
        case NoteField::Centre: t.correction_pct = whole(v, 0, api::kTunePercentMax); break;
        case NoteField::Drift: t.drift_pct = whole(v, 0, api::kTunePercentMax); break;
        case NoteField::Vibrato: t.vibrato_pct = whole(v, 0, api::kTuneVibratoPercentMax); break;
        case NoteField::Transition:
            t.transition_ms = whole(v, 0, api::kTuneTransitionMsMax);
            break;
        case NoteField::Formant:
            t.formant_cents = whole(v, api::kTuneFormantMin, api::kTuneFormantMax);
            break;
        case NoteField::Gain:
            t.gain_db = std::clamp(std::round(v * 100.0) / 100.0, api::kTuneGainDbMin,
                                   api::kTuneGainDbMax);
            break;
        case NoteField::Rate:
            t.vibrato_rate_hz = std::clamp(std::round(v * 100.0) / 100.0, kMinVibratoRateHz,
                                           api::kTuneVibratoRateMaxHz);
            break;
        case NoteField::Depth:
            t.vibrato_depth_cents = whole(v, 0, api::kTuneVibratoDepthMax);
            break;
        case NoteField::Delay:
            t.vibrato_delay_ms = whole(v, 0, api::kTuneVibratoTimeMsMax);
            break;
        case NoteField::Attack:
            t.vibrato_attack_ms = whole(v, 0, api::kTuneVibratoTimeMsMax);
            break;
    }
}

bool added_vibrato_field(NoteField f) {
    return f == NoteField::Rate || f == NoteField::Depth || f == NoteField::Delay ||
           f == NoteField::Attack;
}

}  // namespace

double field_value(const api::TuneNote& t, NoteField field) {
    switch (field) {
        case NoteField::Centre: return t.correction_pct;
        case NoteField::Drift: return t.drift_pct;
        case NoteField::Vibrato: return t.vibrato_pct;
        case NoteField::Transition: return t.transition_ms;
        case NoteField::Formant: return t.formant_cents;
        case NoteField::Gain: return t.gain_db;
        case NoteField::Rate: return t.vibrato_rate_hz;
        case NoteField::Depth: return t.vibrato_depth_cents;
        case NoteField::Delay: return t.vibrato_delay_ms;
        case NoteField::Attack: return t.vibrato_attack_ms;
    }
    return 0.0;
}

bool note_field(const std::string& name, NoteField& out) {
    static constexpr const char* kNames[] = {"centre", "drift", "vibrato", "transition",
                                             "formant", "gain",  "rate",   "depth",
                                             "delay",   "attack"};
    for (int i = 0; i < int(sizeof(kNames) / sizeof(kNames[0])); ++i) {
        if (name == kNames[i]) {
            out = NoteField(i);
            return true;
        }
    }
    return false;
}

bool PitchEditorModel::correct_all(std::string& why) {
    if (!editable(why)) return false;
    begin_gesture();
    for (EditNote& n : notes_) {
        place(n, nearest_degree(n.sung_cents, key_, scale_));
        n.tune.correction_pct = whole(amount_, 0, api::kTunePercentMax);
        n.tune.drift_pct = kNaturalDriftPct;
    }
    end_gesture();
    status_ = "Every note aimed at " + std::string(scale_ == pitch::Scale::Chromatic
                                                       ? "the nearest semitone"
                                                       : "the key") +
              "; Apply to hear it";
    return true;
}

bool PitchEditorModel::set_value(NoteField field, double value, std::string& why) {
    if (!has_selection(why)) return false;
    if (!std::isfinite(value)) return refuse(why, "pitch: that is not a number");
    if (added_vibrato_field(field) && with_added_vibrato() != selection_.size()) {
        return refuse(why, selection_.size() == 1
                               ? "pitch: turn Add vibrato on first"
                               : "pitch: turn Add vibrato on for every selected note first");
    }
    begin_gesture();
    for (const int i : selection_.indices()) set_field(notes_[std::size_t(i)].tune, field, value);
    end_gesture();
    changed();
    return true;
}

bool PitchEditorModel::nudge(int semitones, std::string& why) {
    if (!has_selection(why)) return false;
    const bool one = selection_.size() == 1;
    const double shift = 100.0 * double(semitones);
    // All or none: moving only the notes that can would change the intervals.
    for (const int i : selection_.indices()) {
        const EditNote& n = notes_[std::size_t(i)];
        const auto [lo, hi] = reach(n);
        const double to = sounding_cents(n) + shift;
        if (!one && (to < lo - 0.5 || to > hi + 0.5)) {
            return refuse(why, "pitch: a selected note cannot move that far from what was sung; "
                               "none was moved");
        }
    }
    begin_gesture();
    for (const int i : selection_.indices()) {
        EditNote& n = notes_[std::size_t(i)];
        // One note alone lands on a semitone; several keep their intervals.
        place(n, one ? 100.0 * (std::round(sounding_cents(n) / 100.0) + double(semitones))
                     : sounding_cents(n) + shift);
    }
    end_gesture();
    return true;
}

bool PitchEditorModel::toggle_added_vibrato(std::string& why) {
    if (!has_selection(why)) return false;
    const bool all_on = with_added_vibrato() == selection_.size();
    begin_gesture();
    for (const int i : selection_.indices()) {
        api::TuneNote& t = notes_[std::size_t(i)].tune;
        // A note that already has one keeps its own settings.
        if (!all_on && t.vibrato_rate_hz > 0.0) continue;
        t.vibrato_rate_hz = all_on ? 0.0 : kVibratoRateHz;
        t.vibrato_depth_cents = all_on ? 0 : kVibratoDepthCents;
        t.vibrato_delay_ms = all_on ? 0 : kVibratoDelayMs;
        t.vibrato_attack_ms = all_on ? 0 : kVibratoAttackMs;
    }
    end_gesture();
    changed();
    return true;
}

bool PitchEditorModel::split(std::size_t frame, std::string& why) {
    if (!one_selected(why)) return false;
    const std::size_t i = std::size_t(selection_.primary());
    const EditNote whole_note = notes_[i];
    const std::size_t start = std::size_t(whole_note.tune.start);
    const std::size_t end = std::size_t(whole_note.tune.end);
    const auto shortest = std::size_t(kMinSplitSeconds * double(analysis_.contour.rate));
    if (end - start < 2 * shortest) return refuse(why, "pitch: this note is too short to split");
    if (frame <= start || frame >= end) frame = start + (end - start) / 2;
    frame = std::clamp(frame, start + shortest, end - shortest);

    EditNote left = whole_note, right = whole_note;
    left.tune.end = frame;
    right.tune.start = frame;
    left.sung_cents = sung_median(analysis_, start, frame, whole_note.sung_cents);
    right.sung_cents = sung_median(analysis_, frame, end, whole_note.sung_cents);
    begin_gesture();
    notes_[i] = left;
    notes_.insert(notes_.begin() + std::ptrdiff_t(i) + 1, right);
    retarget_unplaced();
    end_gesture();
    return true;
}

bool PitchEditorModel::join_next(std::string& why) {
    if (!one_selected(why)) return false;
    const std::size_t i = std::size_t(selection_.primary());
    if (i + 1 >= notes_.size()) return refuse(why, "pitch: there is no note after this one");
    const EditNote a = notes_[i], b = notes_[i + 1];
    const auto widest = uint64_t(kMaxJoinGapSeconds * double(analysis_.contour.rate));
    if (b.tune.start > a.tune.end + widest) {
        return refuse(why, "pitch: the next note is too far away to join");
    }
    // The longer note's settings are the ones the operator was hearing most.
    const bool first_longer = a.tune.end - a.tune.start >= b.tune.end - b.tune.start;
    EditNote joined = first_longer ? a : b;
    joined.tune.start = a.tune.start;
    joined.tune.end = b.tune.end;
    joined.sung_cents = sung_median(analysis_, std::size_t(a.tune.start),
                                    std::size_t(b.tune.end), joined.sung_cents);
    close_gestures();
    begin_gesture();
    notes_[i] = joined;
    notes_.erase(notes_.begin() + std::ptrdiff_t(i) + 1);
    retarget_unplaced();
    end_gesture();
    return true;
}

bool PitchEditorModel::reset_edits(std::string& why) {
    if (!editable(why)) return false;
    close_gestures();
    begin_gesture();
    notes_ = edit_notes(analysis_, {}, key_, scale_);
    selection_.clear();
    end_gesture();
    changed();
    return true;
}

bool PitchEditorModel::has_selection(std::string& why) {
    if (!editable(why)) return false;
    if (selection_.size() == 0) return refuse(why, "pitch: select a note first");
    return true;
}

bool PitchEditorModel::one_selected(std::string& why) {
    if (!has_selection(why)) return false;
    if (selection_.size() > 1) return refuse(why, "pitch: select one note to split or join");
    return true;
}

}  // namespace sonora::ui_pitch
