// SPDX-License-Identifier: GPL-3.0-or-later
//
// Range edits on several tracks (ADR-0363 sections 4 and 5): nudge, body
// drag and clip gain on the selected range act on every track the range
// reaches (range_targets), as one Compound and one undo step. The plans come
// from the model (range_shift.h, range_clip_gain.h); here the selection
// becomes a request and what the operator must know becomes a held notice.
//
// A region the range cuts is split at the range's edge and only its inside
// part moves. Whether the reference workflow's selection nudge cuts a
// partial clip the same way is not verified (ADR-0363 "Unverified"); this
// keeps the tracks aligned and never carries audio outside the range.
#include <algorithm>

#include "automation_edit.h"
#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "range_targets.h"
#include "sonora/model/range_clip_gain.h"
#include "sonora/model/range_shift.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

// A clip gain change on a range ramps in and out at a cut edge over a
// second / kGainRampDivisor (5 ms), so the step does not click.
constexpr Frames kGainRampDivisor = 200;

// The range's audio tracks as ids, and the MIDI ones it leaves alone by name.
void audio_targets(const Snapshot& s, const std::vector<int>& indices, std::vector<Id>& audio,
                   std::vector<std::string>& midi) {
    for (const int i : indices) {
        if (i < 0 || i >= static_cast<int>(s.edit->tracks.size())) continue;
        const TrackEdit& t = *s.edit->tracks[static_cast<std::size_t>(i)];
        if (t.kind == TrackKind::Midi) midi.push_back(t.name);
        else audio.push_back(t.id);
    }
}

std::string midi_note(const std::vector<std::string>& midi, const char* gesture) {
    if (midi.empty()) return {};
    return std::string(gesture) + ": " + spoken_list(midi) +
           (midi.size() == 1 ? " is a MIDI track and was" : " are MIDI tracks and were") +
           " left alone";
}

}  // namespace

bool EditController::shift_range(Frames delta, const char* gesture, std::string& why) {
    if (!sel_.has_range()) {
        why = "select a time range first; nothing was moved";
        return false;
    }
    if (mode_ == EditMode::Shuffle || mode_ == EditMode::Spot) {
        why = std::string("a range moves over its neighbours, which ") +
              (mode_ == EditMode::Shuffle ? "Shuffle" : "Spot") +
              " does not allow; switch to Slip or Grid. Nothing was moved";
        return false;
    }
    std::vector<Id> audio;
    std::vector<std::string> midi;
    const std::vector<int> targets = selected_tracks();
    audio_targets(snapshot(), targets, audio, midi);
    if (audio.empty()) {
        why = "the range is only on MIDI tracks; nothing was moved";
        return false;
    }
    RangeShiftRequest req{audio, sel_.start, sel_.end, delta};
    const Id first = doc_.reserve_id();
    RangeShiftPlan plan = plan_range_shift(snapshot(), req, first);
    if (!plan.refusal.empty()) {
        why = plan.refusal + "; nothing was moved";
        return false;
    }
    if (plan.moved == 0) {
        why = "there is no region in the selected range; nothing was moved";
        return false;
    }
    // The plan used ids from `first` up; the document hands out none of them.
    if (plan.next_id > first + 1) {
        doc_.reserve_ids(static_cast<std::size_t>(plan.next_id - first - 1));
    }
    std::vector<Member> members = std::move(plan.compound.ops);
    std::vector<std::string> left_names;
    if (automation_follows_edit_) {
        for (const int i : targets) {
            const TrackEdit* t = track(i);
            if (t == nullptr || t->kind == TrackKind::Midi) continue;
            std::vector<const AutomationLane*> left;
            for (EditAutomation& f : follow_move_ops(*t, sel_.start, sel_.end, sel_.start + delta,
                                                     &left)) {
                members.push_back(std::move(f));
            }
            for (std::string& n : lane_labels(*t, left)) left_names.push_back(std::move(n));
        }
    }
    if (!submit_compound(std::move(members), gesture, "moved", why)) return false;
    sel_.start += delta;
    sel_.end += delta;
    sel_.insertion = sel_.start;
    note_left_behind(gesture, left_names);
    const std::string skipped = midi_note(midi, gesture);
    if (!skipped.empty()) {
        follow_notice_ += (follow_notice_.empty() ? "" : ". ") + skipped;
    }
    return true;
}

bool EditController::range_clip_gain(float db, bool absolute, std::string& why) {
    if (!sel_.has_range()) {
        why = "select a region or a time range first; the clip gain was not changed";
        return false;
    }
    std::vector<Id> audio;
    std::vector<std::string> midi;
    audio_targets(snapshot(), selected_tracks(), audio, midi);
    if (audio.empty()) {
        why = "the range is only on MIDI tracks; the clip gain was not changed";
        return false;
    }
    RangeGainRequest req;
    req.tracks = std::move(audio);
    req.from = sel_.start;
    req.to = sel_.end;
    req.db = db;
    req.absolute = absolute;
    req.ramp = std::max<Frames>(1, snapshot().settings.sample_rate / kGainRampDivisor);
    RangeGainPlan plan = plan_range_clip_gain(snapshot(), req);
    if (!plan.refusal.empty()) {
        why = plan.refusal + "; the clip gain was not changed";
        return false;
    }
    if (plan.compound.ops.empty()) {
        why = "there is no region in the selected range whose clip gain would change";
        return false;
    }
    if (!submit_compound(std::move(plan.compound.ops), "Clip Gain", "changed", why)) return false;
    std::string note;
    if (plan.clamped > 0) {
        note = "Clip Gain: " + std::to_string(plan.clamped) +
               (plan.clamped == 1 ? " region reached" : " regions reached") +
               " the limit of clip gain, so the change is smaller there";
    }
    const std::string skipped = midi_note(midi, "Clip Gain");
    if (!skipped.empty()) note += (note.empty() ? "" : ". ") + skipped;
    follow_notice_ = note;
    return true;
}

bool EditController::press_range_move(const Selection& before, const Hit& h, Frames at) {
    if (before.region != kNoId || !before.has_range()) return false;
    if (at < before.start || at >= before.end) return false;
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    const std::vector<int> targets = range_targets(before, n);
    // One track is enough since ADR-0368: the drop may land on another row.
    if (targets.empty()) return false;
    if (std::find(targets.begin(), targets.end(), h.track) == targets.end()) return false;
    const Region* r = find_region(snapshot(), h.region);
    if (r == nullptr) return false;
    sel_ = before;
    drag_.kind = Drag::Kind::Move;
    drag_.range = true;
    drag_.row_to = h.track;
    drag_.copy = drag_alt_;
    drag_.region = r->id;
    drag_.orig_start = drag_.start = r->position;
    drag_.orig_end = drag_.end = r->end();
    return true;
}

}  // namespace sonora::ui
