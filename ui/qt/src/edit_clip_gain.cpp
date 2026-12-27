// SPDX-License-Identifier: GPL-3.0-or-later
//
// Clip gain (Pro Tools' Clip Gain, Logic's region gain): the level of the
// selected region and the line of breakpoints on it. Each change is one
// SetRegionGain and one undo step; the engine plays the result and a render
// bakes it into a new file (engine/control/consolidate.h).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "edit_controller.h"
#include "sonora/model/gain_line_level.h"

namespace sonora::ui {

using namespace model;

namespace {

std::string db_text(float db) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%+.1f dB", static_cast<double>(db));
    return buf;
}

}  // namespace

float EditController::clip_line_db_at(const Region& r, Frames timeline_frame) {
    const Frames src = r.source_offset + (timeline_frame - r.position);
    return static_cast<float>(gain_line_db_at(r.gain_line, src));
}

// Every picked clip at `db`, or `db` louder, as one undo step. A clip at the
// limit stays there; with all of them there the command refuses.
bool EditController::picks_clip_gain(float db, bool absolute, std::string& why) {
    if (linked_only() && refuses_frozen_clips(live_picks(sel_), "changed", why)) return false;
    std::vector<Member> members;
    for (const Id id : live_picks(sel_)) {
        const TrackEdit* t = nullptr;
        const Region* r = find_region(snapshot(), id, &t);
        const float to = absolute ? db : std::clamp(r->gain_db + db, kMinGainDb, kMaxGainDb);
        if (to != r->gain_db) {
            members.push_back(SetRegionGain{t->active_playlist, r->id, to, r->gain_line});
        }
    }
    if (members.empty()) {
        if (absolute) return true;
        why = "the picked clips are already at the limit of clip gain";
        return false;
    }
    return submit_compound(std::move(members), "Clip Gain", "changed", why);
}

bool EditController::set_clip_gain(float db, std::string& why) {
    if (sel_.region == kNoId && sel_.has_range()) return range_clip_gain(db, true, why);
    const TrackEdit* t = nullptr;
    if (selected_region(why) == nullptr) return false;
    const Region* r = find_region(snapshot(), sel_.region, &t);
    if (!(db >= kMinGainDb && db <= kMaxGainDb)) {
        why = "clip gain goes from " + std::to_string(static_cast<int>(kMinGainDb)) + " to +" +
              std::to_string(static_cast<int>(kMaxGainDb)) + " dB";
        return false;
    }
    if (many_picked()) return picks_clip_gain(db, true, why);
    if (r->gain_db == db) return true;
    return submit(SetRegionGain{t->active_playlist, r->id, db, r->gain_line}, why);
}

bool EditController::nudge_clip_gain(float delta_db, std::string& why) {
    if (sel_.region == kNoId && sel_.has_range()) return range_clip_gain(delta_db, false, why);
    if (many_picked()) return picks_clip_gain(delta_db, false, why);
    if (selected_region(why) == nullptr) return false;
    const Region* r = find_region(snapshot(), sel_.region);
    const float to = std::clamp(r->gain_db + delta_db, kMinGainDb, kMaxGainDb);
    if (to == r->gain_db) {
        why = "the clip is already at " + db_text(r->gain_db) + ", the limit of clip gain";
        return false;
    }
    return set_clip_gain(to, why);
}

bool EditController::set_gain_point(Frames at, float db, std::string& why) {
    const TrackEdit* t = nullptr;
    if (selected_region(why) == nullptr) return false;
    const Region* r = find_region(snapshot(), sel_.region, &t);
    if (at < r->position || at >= r->end()) {
        why = "the insertion point is outside the selected region; click inside it first";
        return false;
    }
    if (!(db >= kMinGainDb && db <= kMaxGainDb)) {
        why = "a gain point goes from " + std::to_string(static_cast<int>(kMinGainDb)) + " to +" +
              std::to_string(static_cast<int>(kMaxGainDb)) + " dB";
        return false;
    }
    std::vector<GainPoint> line = r->gain_line;
    const Frames src = r->source_offset + (at - r->position);
    if (line.empty()) {
        // The first point is a dip or a lift: the clip stays as it was at both
        // ends, as Pro Tools' first Clip Gain breakpoint leaves it.
        line.push_back({r->source_offset, 0.0f});
        line.push_back({r->source_offset + r->length, 0.0f});
    }
    const auto next = std::lower_bound(line.begin(), line.end(), src,
                                       [](const GainPoint& p, Frames f) { return p.at < f; });
    if (next != line.end() && next->at == src) {
        next->db = db;
    } else {
        if (line.size() >= kMaxGainPoints) {
            why = "a clip's gain line holds at most " + std::to_string(kMaxGainPoints) + " points";
            return false;
        }
        line.insert(next, GainPoint{src, db});
    }
    return submit(SetRegionGain{t->active_playlist, r->id, r->gain_db, std::move(line)}, why);
}

bool EditController::remove_gain_point(Frames at, std::string& why) {
    const TrackEdit* t = nullptr;
    if (selected_region(why) == nullptr) return false;
    const Region* r = find_region(snapshot(), sel_.region, &t);
    if (r->gain_line.empty()) {
        why = "the selected clip has no gain line";
        return false;
    }
    // The nearest point to `at`, within a tenth of a second of source.
    const Frames src = r->source_offset + (at - r->position);
    const Frames reach = std::max<Frames>(1, snapshot().settings.sample_rate / 10);
    std::size_t best = r->gain_line.size();
    Frames best_d = reach + 1;
    for (std::size_t i = 0; i < r->gain_line.size(); ++i) {
        const Frames d = std::llabs(r->gain_line[i].at - src);
        if (d < best_d) {
            best = i;
            best_d = d;
        }
    }
    if (best == r->gain_line.size()) {
        why = "there is no gain point at the insertion point";
        return false;
    }
    std::vector<GainPoint> line = r->gain_line;
    line.erase(line.begin() + static_cast<std::ptrdiff_t>(best));
    return submit(SetRegionGain{t->active_playlist, r->id, r->gain_db, std::move(line)}, why);
}

bool EditController::clear_gain_line(std::string& why) {
    const TrackEdit* t = nullptr;
    if (selected_region(why) == nullptr) return false;
    const Region* r = find_region(snapshot(), sel_.region, &t);
    if (r->gain_line.empty()) return true;
    return submit(SetRegionGain{t->active_playlist, r->id, r->gain_db, {}}, why);
}

}  // namespace sonora::ui
