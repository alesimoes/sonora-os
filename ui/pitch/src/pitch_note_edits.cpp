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
// Where it takes over from the singer's, which was there from the start.
constexpr int kSungVibratoDelayMs = 100;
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

// The two halves of a moved note stay where they were heard: the cut is as far
// along the heard note as along the sung one.
void split_times(const EditNote& whole_note, EditNote& left, EditNote& right) {
    const api::TuneNote& t = whole_note.tune;
    if (!api::tune_moved(t)) return;
    const double along = double(right.tune.start - t.start) / double(t.end - t.start);
    const auto cut = int32_t(std::lround(t.move_start + along * double(t.move_end - t.move_start)));
    left.tune.move_end = right.tune.move_start = cut;
    for (EditNote* n : {&left, &right}) {
        n->full_start = n->tune.move_start;
        n->full_end = n->tune.move_end;
        n->timing_pct = 100;
    }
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
    const std::vector<int> scope = targets();
    begin_gesture();
    for (const int i : scope) {
        EditNote& n = notes_[std::size_t(i)];
        place(n, nearest_degree(n.sung_cents, key_, scale_));
        n.tune.correction_pct = whole(amount_, 0, api::kTunePercentMax);
        n.tune.drift_pct = kNaturalDriftPct;
    }
    end_gesture();
    status_ = (scope.size() == notes_.size() ? std::string("Every note") : "The selected notes") +
              " aimed at " + std::string(scale_ == pitch::Scale::Chromatic
                                                       ? "the nearest semitone"
                                                       : "the key") +
              "; Listen or Apply to hear it";
    return true;
}

// The first setting of a vibrato of our own. Where the singer had one it takes
// over at the same rate and depth, so the dials shape what was sung instead of
// beating against it.
void PitchEditorModel::start_vibrato(EditNote& n) {
    api::TuneNote& t = n.tune;
    const bool sung = n.sung_rate_hz > 0.0;
    t.vibrato_rate_hz = sung ? std::clamp(std::round(n.sung_rate_hz * 100.0) / 100.0,
                                          kMinVibratoRateHz, api::kTuneVibratoRateMaxHz)
                             : kVibratoRateHz;
    t.vibrato_depth_cents =
        sung ? whole(n.sung_depth_cents, 1, api::kTuneVibratoDepthMax) : kVibratoDepthCents;
    t.vibrato_delay_ms = sung ? kSungVibratoDelayMs : kVibratoDelayMs;
    t.vibrato_attack_ms = kVibratoAttackMs;
    if (sung) t.vibrato_pct = 0;
}

bool PitchEditorModel::set_value(NoteField field, double value, std::string& why) {
    if (!editable(why)) return false;
    if (!std::isfinite(value)) return refuse(why, "pitch: that is not a number");
    begin_gesture();
    for (const int i : targets()) {
        EditNote& n = notes_[std::size_t(i)];
        if (added_vibrato_field(field) && !(n.tune.vibrato_rate_hz > 0.0)) start_vibrato(n);
        set_field(n.tune, field, value);
    }
    changed();
    end_gesture();
    return true;
}

bool PitchEditorModel::nudge(int semitones, std::string& why) {
    if (!editable(why)) return false;
    const std::vector<int> scope = targets();
    const bool one = scope.size() == 1;
    const double shift = 100.0 * double(semitones);
    // All or none: moving only the notes that can would change the intervals.
    for (const int i : scope) {
        const EditNote& n = notes_[std::size_t(i)];
        const auto [lo, hi] = reach(n);
        const double to = sounding_cents(n) + shift;
        if (!one && (to < lo - 0.5 || to > hi + 0.5)) {
            return refuse(why, "pitch: a note cannot move that far from what was sung; "
                               "none was moved");
        }
    }
    begin_gesture();
    for (const int i : scope) {
        EditNote& n = notes_[std::size_t(i)];
        // One note alone lands on a semitone; several keep their intervals.
        place(n, one ? 100.0 * (std::round(sounding_cents(n) / 100.0) + double(semitones))
                     : sounding_cents(n) + shift);
    }
    end_gesture();
    return true;
}

bool PitchEditorModel::toggle_added_vibrato(std::string& why) {
    if (!editable(why)) return false;
    const std::vector<int> scope = targets();
    const bool all_on = with_added_vibrato() == scope.size();
    begin_gesture();
    for (const int i : scope) {
        EditNote& n = notes_[std::size_t(i)];
        if (!all_on) {
            // A note that already has one keeps its own settings.
            if (!(n.tune.vibrato_rate_hz > 0.0)) start_vibrato(n);
            continue;
        }
        n.tune.vibrato_rate_hz = 0.0;
        n.tune.vibrato_depth_cents = 0;
        n.tune.vibrato_delay_ms = 0;
        n.tune.vibrato_attack_ms = 0;
        // Ours had taken over from the singer's: that one is back.
        if (n.sung_rate_hz > 0.0 && n.tune.vibrato_pct == 0) n.tune.vibrato_pct = 100;
    }
    changed();
    end_gesture();
    return true;
}

int PitchEditorModel::note_to_split(std::size_t frame) const {
    if (selection_.size() == 1) return selection_.primary();
    for (std::size_t i = 0; i < notes_.size(); ++i) {
        if (frame > notes_[i].tune.start && frame < notes_[i].tune.end) return int(i);
    }
    return -1;
}

bool PitchEditorModel::split(std::size_t frame, std::string& why) {
    if (!editable(why)) return false;
    const int which = note_to_split(frame);
    if (which < 0) return refuse(why, "pitch: click a note where it should be cut, then Split");
    const std::size_t i = std::size_t(which);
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
    find_sung_vibrato(analysis_, left);
    find_sung_vibrato(analysis_, right);
    split_times(whole_note, left, right);
    close_gestures();
    begin_gesture();
    notes_[i] = left;
    notes_.insert(notes_.begin() + std::ptrdiff_t(i) + 1, right);
    selection_.only(int(i));
    retarget_unplaced();
    end_gesture();
    return true;
}

bool PitchEditorModel::join_next(std::string& why) {
    if (!editable(why)) return false;
    if (selection_.size() == 0) return refuse(why, "pitch: select the notes to join first");
    const std::size_t first = std::size_t(selection_.indices().front());
    const std::size_t last =
        selection_.size() == 1 ? first + 1 : std::size_t(selection_.indices().back());
    if (last >= notes_.size()) return refuse(why, "pitch: there is no note after this one");
    if (selection_.size() > 1 && last - first + 1 != selection_.size()) {
        return refuse(why, "pitch: the notes to join must follow each other");
    }
    const auto widest = uint64_t(kMaxJoinGapSeconds * double(analysis_.contour.rate));
    // The longest note's settings are the ones the operator was hearing most.
    std::size_t longest = first;
    for (std::size_t i = first; i <= last; ++i) {
        const api::TuneNote& t = notes_[i].tune;
        if (i > first && t.start > notes_[i - 1].tune.end + widest) {
            return refuse(why, "pitch: the next note is too far away to join");
        }
        const api::TuneNote& best = notes_[longest].tune;
        if (t.end - t.start > best.end - best.start) longest = i;
    }
    EditNote joined = notes_[longest];
    const EditNote &a = notes_[first], &b = notes_[last];
    joined.tune.start = a.tune.start;
    joined.tune.end = b.tune.end;
    joined.tune.move_start = a.tune.move_start;
    joined.tune.move_end = b.tune.move_end;
    joined.full_start = a.tune.move_start;
    joined.full_end = b.tune.move_end;
    joined.timing_pct = 100;
    joined.sung_cents = sung_median(analysis_, std::size_t(joined.tune.start),
                                    std::size_t(joined.tune.end), joined.sung_cents);
    find_sung_vibrato(analysis_, joined);
    close_gestures();
    begin_gesture();
    notes_[first] = joined;
    notes_.erase(notes_.begin() + std::ptrdiff_t(first) + 1, notes_.begin() + std::ptrdiff_t(last) + 1);
    selection_.only(int(first));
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

}  // namespace sonora::ui_pitch
