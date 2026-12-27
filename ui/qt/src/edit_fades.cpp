// SPDX-License-Identifier: GPL-3.0-or-later
//
// Region fades and crossfades under the Smart Tool and by command.
#include "edit_controller.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "sonora/fade_curve.h"
#include "edit_controller_detail.h"
#include "edit_fade_plan.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

// --- fades ---

bool EditController::set_region_fade(Id region, FadeEnd end, Frames length, std::string& why) {
    FadePlan plan;
    return plan_region_fade(region, end, length, nullptr, plan, why) &&
           submit_fade_plan(plan, 0, why);
}

// Fade to Start / Fade to End: from the insertion point to the region's
// start or end, on every selected track that has a region under the point.
bool EditController::fade_at_insertion(FadeEnd end, std::string& why) {
    std::vector<int> tracks;
    if (!fade_tracks(tracks, why)) return false;
    const bool several = tracks.size() > 1;
    FadePlan plan;
    std::size_t done = 0;
    for (const int index : tracks) {
        const TrackEdit* t = track(index);
        if (t != nullptr && (t->kind == TrackKind::Midi || active(t) == nullptr)) {
            why = t->name + " is a MIDI track; there are no audio fades on it. Nothing was faded.";
            return false;
        }
        if (several && refuses_frozen(index, "faded", why)) return false;
        int at = index;
        const Region* r = several ? region_at(index, sel_.insertion) : target_region(at);
        if (r == nullptr || sel_.insertion <= r->position) {
            if (several) continue;
            why = "the insertion point is not inside a region on " +
                  (t != nullptr ? t->name : std::string("the selected track")) +
                  "; put it between a region's start and end, or select a range for F";
            return false;
        }
        const Frames length = end == FadeEnd::In ? sel_.insertion - r->position
                                                 : r->end() - sel_.insertion;
        std::string reason;
        if (!plan_region_fade(r->id, end, length, nullptr, plan, reason)) {
            why = several ? t->name + ": " + reason + ". Nothing was faded." : reason;
            return false;
        }
        ++done;
    }
    if (done == 0) {
        why = "the insertion point is not inside a region on any of the " +
              std::to_string(tracks.size()) + " selected tracks";
        return false;
    }
    return submit_fade_plan(plan, 0, why);
}

bool EditController::fade_to_start(std::string& why) { return fade_at_insertion(FadeEnd::In, why); }

bool EditController::fade_to_end(std::string& why) { return fade_at_insertion(FadeEnd::Out, why); }

bool EditController::fade_selection(std::string& why) {
    std::vector<TrackFadeTarget> targets;
    if (!collect_fade_targets(targets, why)) return false;
    FadePlan plan;
    note_replaced(targets, plan);
    for (const TrackFadeTarget& t : targets) {
        std::string reason;
        if (plan_fade_target(t, t.target.length, t.target.align, nullptr, plan, reason)) continue;
        why = targets.size() > 1 ? t.track + ": " + reason + ". Nothing was faded."
                                 : reason;
        return false;
    }
    return submit_fade_plan(plan, targets.size(), why);
}

std::optional<Member> EditController::exact_fade(int row) const {
    const Playlist* playlist = active(track(row));
    if (playlist == nullptr) return std::nullopt;
    const Playlist& p = *playlist;
    for (const Crossfade& x : p.crossfades) {
        const Region* r = region_on(p, x.right);
        if (r == nullptr) continue;
        Frames before = 0, after = 0;
        crossfade_extent(x, before, after);
        if (sel_.start == r->position - before && sel_.end == r->position + after) {
            // Removing it brings back any fade a region keeps under it: none
            // for a crossfade made here, which drops them, but a document
            // from elsewhere or an older build can have them. One that would run into what is at its region's other end
            // comes back shortened to meet it: the model does that
            // (RemoveCrossfade, PR #69), because the operator cannot see
            // or edit that fade while the other end is crossfaded.
            return Member(RemoveCrossfade{p.id, x.left, x.right});
        }
    }
    for (const Region& r : p.regions) {
        const RegionFades f = region_fades(p, r);
        const bool in = f.in > 0 && sel_.start == r.position && sel_.end == r.position + f.in;
        const bool out = f.out > 0 && sel_.start == r.end() - f.out && sel_.end == r.end();
        if (!in && !out) continue;
        Fade gone = in ? r.fade_in : r.fade_out;
        gone.length = 0;
        return Member(SetFade{p.id, r.id, in ? FadeEnd::In : FadeEnd::Out, gone});
    }
    return std::nullopt;
}

bool EditController::clear_fade_at_selection(bool& done, std::string& why) {
    done = false;
    if (sel_.region != kNoId || !sel_.has_range()) return true;
    const std::vector<int> rows = selected_tracks();
    // On tracks picked by hand Clear clears the range; on one track, and on
    // an Edit group that has this very fade on each, it clears the fade.
    if (rows.size() > 1) {
        const std::vector<int> linked = linked_rows({lead_track()});
        if (!std::includes(linked.begin(), linked.end(), rows.begin(), rows.end())) return true;
    }
    std::vector<Member> members;
    for (const int row : rows) {
        std::optional<Member> fade = exact_fade(row);
        if (!fade) return true;
        members.push_back(std::move(*fade));
    }
    if (members.empty()) return true;
    done = true;
    if (members.size() == 1) return submit(to_operation(members.front()), why);
    return submit_compound(std::move(members), "Clear Fades", "cleared", why);
}

}  // namespace sonora::ui
