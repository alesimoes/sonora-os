// SPDX-License-Identifier: GPL-3.0-or-later
//
// Notes in time (ADR-0398 section 4): a sideways drag, the proposals that put
// notes on the grid or on another track, and how much of a move is kept.
// Nothing is aligned until the operator accepts it.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

#include "sonora/ui_pitch/note_times.h"
#include "sonora/ui_pitch/pitch_editor_model.h"

namespace sonora::ui_pitch {
namespace {

// Closer than this to its place a note is on it.
constexpr double kOnTheSpotMs = 5.0;

std::string notes_text(std::size_t n) { return std::to_string(n) + (n == 1 ? " note" : " notes"); }

bool same_times(const EditNote& a, const EditNote& b) {
    return a.tune.move_start == b.tune.move_start && a.tune.move_end == b.tune.move_end;
}

// A note moved by hand, or pushed by its neighbour: all of the move is there.
void keep_whole(EditNote& n) {
    n.full_start = n.tune.move_start;
    n.full_end = n.tune.move_end;
    n.timing_pct = 100;
}

int64_t nearest(const std::vector<uint64_t>& places, int64_t at) {
    const auto next = std::lower_bound(places.begin(), places.end(), uint64_t(std::max<int64_t>(0, at)));
    if (next == places.end()) return int64_t(places.back());
    if (next == places.begin()) return int64_t(*next);
    const auto before = int64_t(*(next - 1)), after = int64_t(*next);
    return at - before <= after - at ? before : after;
}

}  // namespace

bool PitchEditorModel::can_time(std::string& why) {
    if (!editable(why)) return false;
    if (capability_.timing) return true;
    return refuse(why, "pitch: this engine cannot move notes in time (it does not offer "
                       "pitch.tune.time)");
}

TimeRoom PitchEditorModel::room() const {
    return {uint64_t(analysis_.contour.length), analysis_.contour.rate};
}

// Takes `next` as the notes. Those whose place changed keep all of it.
void PitchEditorModel::take_times(std::vector<EditNote> next) {
    for (std::size_t i = 0; i < next.size(); ++i) {
        if (!same_times(next[i], notes_[i])) keep_whole(next[i]);
    }
    notes_ = std::move(next);
    changed();
}

bool PitchEditorModel::drag_time_to(int64_t frames, NotePart part, std::string& why) {
    if (drag_index_ < 0) return refuse(why, "pitch: press on a note to drag it");
    if (!can_time(why)) return false;
    std::vector<TimeMove> moves;
    for (const int i : selection_.indices()) {
        // An edge is one note's; the body takes the whole selection along.
        if (part != NotePart::Body && i != drag_index_) continue;
        const api::TuneNote& t = drag_notes_[std::size_t(i)].tune;
        moves.push_back({i, t.move_start + (part == NotePart::End ? 0 : frames),
                         t.move_end + (part == NotePart::Start ? 0 : frames)});
    }
    const double share = largest_share(drag_notes_, moves, room());
    std::vector<EditNote> next = with_moves(drag_notes_, moves, share);
    for (std::size_t i = 0; i < next.size(); ++i) {
        if (!same_times(next[i], drag_notes_[i])) keep_whole(next[i]);
    }
    notes_ = std::move(next);
    changed();
    status_ = share < 1.0 ? "As far as the notes around it leave room" : std::string();
    return true;
}

bool PitchEditorModel::propose_timing(const std::vector<uint64_t>& places, double reach_ms,
                                      const std::string& to_what, std::string& why) {
    if (!can_time(why)) return false;
    proposals_.clear();
    if (places.empty()) return refuse(why, "pitch: nothing to align to: " + to_what + " is empty here");
    const double ms = double(analysis_.contour.rate) / 1000.0;
    std::map<int64_t, TimeProposal> by_place;  // one note a place: the nearest
    std::size_t far = 0;
    for (const int i : targets()) {
        const int64_t at = api::tune_heard_start(notes_[std::size_t(i)].tune);
        const int64_t place = nearest(places, at);
        const int64_t shift = place - at;
        if (std::fabs(double(shift)) > reach_ms * ms) {
            ++far;
            continue;
        }
        const auto taken = by_place.find(place);
        if (taken != by_place.end() && std::llabs(taken->second.shift) <= std::llabs(shift)) continue;
        by_place[place] = TimeProposal{i, shift, true};
    }
    for (const auto& [place, p] : by_place) {
        if (std::fabs(double(p.shift)) >= kOnTheSpotMs * ms) proposals_.push_back(p);
    }
    std::sort(proposals_.begin(), proposals_.end(),
              [](const TimeProposal& a, const TimeProposal& b) { return a.note < b.note; });
    const std::string left = far == 0 ? std::string() : "; " + notes_text(far) + " too far from it, left";
    status_ = proposals_.empty()
                  ? "Nothing to move to " + to_what + left
                  : notes_text(proposals_.size()) + " would move to " + to_what + left +
                        ". Click a tag to leave that note, then Move";
    return true;
}

bool PitchEditorModel::toggle_proposal(int note) {
    for (TimeProposal& p : proposals_) {
        if (p.note != note) continue;
        p.accepted = !p.accepted;
        return true;
    }
    return false;
}

std::size_t PitchEditorModel::accepted_proposals() const {
    return std::size_t(std::count_if(proposals_.begin(), proposals_.end(),
                                     [](const TimeProposal& p) { return p.accepted; }));
}

bool PitchEditorModel::set_timing_amount(double percent, std::string& why) {
    if (!(percent >= 0.0 && percent <= 100.0)) {
        return refuse(why, "pitch: the timing amount is 0 to 100 percent");
    }
    timing_amount_ = percent;
    return true;
}

bool PitchEditorModel::accept_timing(std::string& why) {
    if (!can_time(why)) return false;
    if (accepted_proposals() == 0) {
        return refuse(why, "pitch: no note is marked to move; use Align first");
    }
    std::vector<TimeMove> part, whole;
    for (const TimeProposal& p : proposals_) {
        if (!p.accepted) continue;
        const api::TuneNote& t = notes_[std::size_t(p.note)].tune;
        const int64_t shift = std::llround(double(p.shift) * timing_amount_ / 100.0);
        part.push_back({p.note, t.move_start + shift, t.move_end + shift});
        whole.push_back({p.note, t.move_start + p.shift, t.move_end + p.shift});
    }
    std::size_t clipped = 0;
    std::vector<EditNote> next = move_each(notes_, part, room(), clipped);
    const std::vector<EditNote> full = with_moves(notes_, whole, 1.0);
    close_gestures();
    begin_gesture();
    const std::vector<EditNote> before = notes_;
    take_times(std::move(next));
    // A first move keeps where 100 % would have been, so TIMING can go on
    // from here; one on top of another, or cut short, is whole as it stands.
    for (std::size_t i = 0; clipped == 0 && i < notes_.size(); ++i) {
        if (same_times(notes_[i], before[i]) || api::tune_moved(before[i].tune)) continue;
        notes_[i].full_start = full[i].tune.move_start;
        notes_[i].full_end = full[i].tune.move_end;
        notes_[i].timing_pct = int(std::lround(timing_amount_));
    }
    end_gesture();
    proposals_.clear();
    status_ = notes_text(part.size()) + " moved" +
              (clipped == 0 ? std::string() : ", " + std::to_string(clipped) + " only part of the way") +
              "; Listen or Apply to hear it";
    return true;
}

bool PitchEditorModel::was_moved(std::size_t i) const {
    return notes_[i].full_start != 0 || notes_[i].full_end != 0;
}

bool PitchEditorModel::set_timing(double percent, std::string& why) {
    if (!can_time(why)) return false;
    if (!(percent >= 0.0 && percent <= 100.0)) {
        return refuse(why, "pitch: the timing amount is 0 to 100 percent");
    }
    std::vector<TimeMove> moves;
    for (const int i : targets()) {
        if (!was_moved(std::size_t(i))) continue;
        const EditNote& n = notes_[std::size_t(i)];
        moves.push_back({i, std::llround(double(n.full_start) * percent / 100.0),
                         std::llround(double(n.full_end) * percent / 100.0)});
    }
    if (moves.empty()) {
        return refuse(why, "pitch: these notes sound when they were sung; drag one sideways or use "
                           "Align first");
    }
    const double share = largest_share(notes_, moves, room());
    std::vector<EditNote> next = with_moves(notes_, moves, share);
    std::vector<char> chosen(next.size(), 0);
    for (const TimeMove& m : moves) {
        EditNote& n = next[std::size_t(m.note)];
        n.timing_pct = int(std::lround(n.timing_pct + share * (percent - n.timing_pct)));
        chosen[std::size_t(m.note)] = 1;
    }
    for (std::size_t i = 0; i < next.size(); ++i) {
        if (!chosen[i] && !same_times(next[i], notes_[i])) keep_whole(next[i]);
    }
    begin_gesture();
    notes_ = std::move(next);
    changed();
    end_gesture();
    return true;
}

}  // namespace sonora::ui_pitch
