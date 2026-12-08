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
    for (EditNote& n : notes_) {
        place(n, nearest_degree(n.sung_cents, key_, scale_));
        n.tune.correction_pct = whole(amount_, 0, api::kTunePercentMax);
        n.tune.drift_pct = kNaturalDriftPct;
    }
    status_ = "Every note aimed at " + std::string(scale_ == pitch::Scale::Chromatic
                                                       ? "the nearest semitone"
                                                       : "the key") +
              "; Apply to hear it";
    return true;
}

bool PitchEditorModel::set_value(NoteField field, double value, std::string& why) {
    if (!selected_note(why)) return false;
    if (!std::isfinite(value)) return refuse(why, "pitch: that is not a number");
    api::TuneNote& t = notes_[std::size_t(selected_)].tune;
    if (added_vibrato_field(field) && t.vibrato_rate_hz <= 0.0) {
        return refuse(why, "pitch: turn Add vibrato on first");
    }
    set_field(t, field, value);
    changed();
    return true;
}

bool PitchEditorModel::nudge(int semitones, std::string& why) {
    if (!selected_note(why)) return false;
    EditNote& n = notes_[std::size_t(selected_)];
    // From the nearest semitone of what sounds, so one press lands on a note.
    place(n, 100.0 * (std::round(sounding_cents(n) / 100.0) + double(semitones)));
    return true;
}

bool PitchEditorModel::toggle_added_vibrato(std::string& why) {
    if (!selected_note(why)) return false;
    api::TuneNote& t = notes_[std::size_t(selected_)].tune;
    const bool on = t.vibrato_rate_hz > 0.0;
    t.vibrato_rate_hz = on ? 0.0 : kVibratoRateHz;
    t.vibrato_depth_cents = on ? 0 : kVibratoDepthCents;
    t.vibrato_delay_ms = on ? 0 : kVibratoDelayMs;
    t.vibrato_attack_ms = on ? 0 : kVibratoAttackMs;
    changed();
    return true;
}

bool PitchEditorModel::split(std::size_t frame, std::string& why) {
    if (!selected_note(why)) return false;
    const std::size_t i = std::size_t(selected_);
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
    notes_[i] = left;
    notes_.insert(notes_.begin() + std::ptrdiff_t(i) + 1, right);
    retarget_unplaced();
    return true;
}

bool PitchEditorModel::join_next(std::string& why) {
    if (!selected_note(why)) return false;
    const std::size_t i = std::size_t(selected_);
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
    notes_[i] = joined;
    notes_.erase(notes_.begin() + std::ptrdiff_t(i) + 1);
    drag_index_ = -1;
    retarget_unplaced();
    return true;
}

bool PitchEditorModel::reset_edits(std::string& why) {
    if (!editable(why)) return false;
    notes_ = edit_notes(analysis_, {}, key_, scale_);
    selected_ = -1;
    drag_index_ = -1;
    changed();
    return true;
}

bool PitchEditorModel::selected_note(std::string& why) {
    if (!editable(why)) return false;
    if (selected_ < 0) return refuse(why, "pitch: select a note first");
    return true;
}

}  // namespace sonora::ui_pitch
