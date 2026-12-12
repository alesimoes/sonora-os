// SPDX-License-Identifier: GPL-3.0-or-later
//
// A time range moved or copied to another track at the same time (ADR-0368).
// The members are the ones Cut and Paste already make (copy_range,
// clear_range, paste_clip), over two playlists or more, in one Compound: one
// undo step restores every track it touched.
//
// Every member is planned against the one starting snapshot, so a playlist
// is cleared exactly once: a second clear_range over the same stale playlist
// would name regions the first one has already split or removed.
#include <algorithm>
#include <cmath>

#include "edit_clipboard.h"
#include "edit_controller.h"
#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

// How far the pointer may wander sideways while a range is dragged to another
// track before the drop moves it in time too.
constexpr double kRangeDeadZonePx = 6.0;

// One playlist's span to clear, and the track it belongs to (for refusals).
struct ClearSpan {
    const Playlist* playlist = nullptr;
    const TrackEdit* track = nullptr;
    Frames a = 0, b = 0;
};

// Adds [a, b) on `t`'s active playlist; a span already planned there grows
// to the union when they meet, and false when they do not (decision 2).
bool add_span(std::vector<ClearSpan>& spans, const TrackEdit& t, Frames a, Frames b) {
    const Playlist* p = active(&t);
    for (ClearSpan& s : spans) {
        if (s.playlist != p) continue;
        if (b < s.a || a > s.b) return false;
        s.a = std::min(s.a, a);
        s.b = std::max(s.b, b);
        return true;
    }
    spans.push_back(ClearSpan{p, &t, a, b});
    return true;
}

std::string channels_word(std::uint16_t channels) {
    if (channels == 1) return "mono";
    if (channels == 2) return "stereo";
    return std::to_string(channels) + "-channel";
}

std::string midi_left_alone(const std::vector<std::string>& midi, const char* gesture) {
    if (midi.empty()) return {};
    return std::string(gesture) + ": " + spoken_list(midi) +
           (midi.size() == 1 ? " is a MIDI track and was" : " are MIDI tracks and were") +
           " left alone";
}

// The automation lanes of `t` holding a point inside [a, b).
std::vector<const AutomationLane*> lanes_with_points(const TrackEdit& t, Frames a, Frames b) {
    std::vector<const AutomationLane*> out;
    for (const auto& lane : t.automation) {
        const bool any = std::any_of(lane->points.begin(), lane->points.end(),
                                     [a, b](const AutomationPoint& p) { return p.at >= a && p.at < b; });
        if (any) out.push_back(lane.get());
    }
    return out;
}

}  // namespace

bool EditController::transfer_range(int row_offset, Frames time_delta, bool copy,
                                    std::string& why) {
    const char* gesture = copy ? "Copy Range" : "Move Range";
    const std::string nothing = copy ? "; nothing was copied" : "; nothing was moved";
    if (!sel_.has_range() || sel_.region != kNoId) {
        why = "select a time range first" + nothing;
        return false;
    }
    if (mode_ == EditMode::Shuffle || mode_ == EditMode::Spot) {
        why = std::string("a range moves over its neighbours, which ") +
              (mode_ == EditMode::Shuffle ? "Shuffle" : "Spot") +
              " does not allow; switch to Slip or Grid" + nothing;
        return false;
    }
    if (row_offset == 0 && time_delta == 0) {
        why = "the range would land where it already is" + nothing;
        return false;
    }
    const Frames a = sel_.start, b = sel_.end;
    const Frames to = a + time_delta;
    if (to < 0) {
        why = "the range would start before the session's start" + nothing;
        return false;
    }
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    std::vector<int> sources;
    std::vector<std::string> midi;
    for (const int i : selected_tracks()) {
        const TrackEdit* t = track(i);
        if (t == nullptr) continue;
        if (t->kind == TrackKind::Midi) midi.push_back(t->name);
        else sources.push_back(i);
    }
    if (sources.empty()) {
        why = "the range is only on MIDI tracks" + nothing;
        return false;
    }
    // Every destination is checked before anything is planned: the edit is
    // refused whole, never done on the tracks that happen to fit.
    for (const int i : sources) {
        const int d = i + row_offset;
        if (d < 0 || d >= n) {
            why = "there is no track " + std::string(row_offset > 0 ? "below " : "above ") +
                  track(row_offset > 0 ? n - 1 : 0)->name + " for the range on " + track(i)->name +
                  nothing;
            return false;
        }
        const TrackEdit& dest = *track(d);
        if (dest.kind == TrackKind::Midi) {
            why = dest.name + " is a MIDI track and cannot take audio" + nothing;
            return false;
        }
        const Playlist* p = active(&dest);
        if (p == nullptr) {
            why = dest.name + " has no playlist to take the range" + nothing;
            return false;
        }
        if (p->freeze) {
            why = dest.name + " is frozen; unfreeze it first" + nothing;
            return false;
        }
    }
    std::vector<Clip> clips(sources.size());
    bool any = false;
    for (std::size_t k = 0; k < sources.size(); ++k) {
        any = copy_range(snapshot(), *track(sources[k]), a, b, clips[k]) || any;
    }
    if (!any) {
        why = "there is no region in the selected range" + nothing;
        return false;
    }
    // No down-mix and no split: a stereo piece on a mono track (or the
    // reverse) would change the material without saying so.
    for (std::size_t k = 0; k < sources.size(); ++k) {
        const TrackEdit& from = *track(sources[k]);
        const TrackEdit& dest = *track(sources[k] + row_offset);
        if (clips[k].empty() || clips[k].channels == dest.channels) continue;
        why = "the range on " + from.name + " is " + channels_word(clips[k].channels) + " and " +
              dest.name + " is " + channels_word(dest.channels) + nothing;
        return false;
    }
    std::vector<ClearSpan> spans;
    for (const int i : sources) {
        const bool met = (copy || add_span(spans, *track(i), a, b)) &&
                         add_span(spans, *track(i + row_offset), to, to + (b - a));
        if (!met) {
            why = "on " + track(i + row_offset)->name +
                  " the range's old and new places do not meet; move it in two steps" + nothing;
            return false;
        }
    }
    std::vector<Member> members;
    const auto next = [this]() { return doc_.reserve_id(); };
    for (const ClearSpan& s : spans) clear_range(*s.playlist, s.a, s.b, next, members);
    for (std::size_t k = 0; k < sources.size(); ++k) {
        paste_clip(*active(track(sources[k] + row_offset)), to, clips[k], next, members, false);
    }
    std::vector<std::string> stayed;
    if (!copy) {
        for (const int i : sources) {
            for (std::string& l : lane_labels(*track(i), lanes_with_points(*track(i), a, b))) {
                stayed.push_back(std::move(l));
            }
        }
    }
    if (!submit_compound(std::move(members), gesture, copy ? "copied" : "moved", why)) return false;

    std::vector<int> dest;
    for (const int i : sources) dest.push_back(i + row_offset);
    const int count = static_cast<int>(dest.size());
    select_span(dest.front(), count, to, to + (b - a));
    if (dest.back() - dest.front() + 1 != count) {
        sel_.tracks = 1;
        sel_.picked = dest;
    }
    follow_notice_.clear();
    if (!stayed.empty()) {
        follow_notice_ = std::string(gesture) + ": the automation of " + spoken_list(stayed) +
                         " stays on its own track, as it drives that track's controls";
    }
    const std::string skipped = midi_left_alone(midi, gesture);
    if (!skipped.empty()) follow_notice_ += (follow_notice_.empty() ? "" : ". ") + skipped;
    why.clear();
    return true;
}

void EditController::move_range_drag(double x, double y) {
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    drag_.row_to = std::clamp(view_.track_at(y), 0, std::max(0, n - 1));
    drag_.copy = drag_alt_;
    // Inside the dead zone, or with Shift, the time is held exactly: a drag
    // meant to go straight down never lands a few samples off (ADR-0368).
    Frames to = drag_.orig_start;
    if (!drag_shift_ && std::abs(x - drag_.press_x) >= kRangeDeadZonePx) {
        to = snapped(drag_.orig_start + (view_.frame_at(x) - drag_.press_frame));
    }
    drag_.start = to;
    drag_.end = to + (drag_.orig_end - drag_.orig_start);
}

bool EditController::release_range_drag(const Drag& d, std::string& why) {
    const Frames delta = d.start - d.orig_start;
    const int rows = d.row_to < 0 ? 0 : d.row_to - d.track;
    if (rows == 0 && !d.copy) return delta == 0 || shift_range(delta, "Move", why);
    if (rows == 0 && delta == 0) return true;   // a copy dropped where it was
    return transfer_range(rows, delta, d.copy, why);
}

}  // namespace sonora::ui
