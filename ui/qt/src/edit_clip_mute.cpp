// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mute Clip: the selected clips silenced, or heard again, on the timeline.
// The model has no operation that sets a region's mute, so each clip is taken
// out and put back as it was with the flag turned, in one Compound: one undo
// step, and the crossfades and clip groups it was in are made again.
#include <algorithm>
#include <functional>
#include <map>

#include "edit_controller.h"
#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

std::vector<Id> EditController::clips_in_hand() const {
    std::vector<Id> out;
    const auto add = [&out](Id id) {
        if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    };
    for (const Id id : live_picks(sel_)) {
        for (const Id member : unit_of(snapshot(), id)) add(member);
    }
    if (!out.empty() || sel_.region != kNoId || !sel_.has_range()) return out;
    for (const int i : selected_tracks()) {
        const Playlist* p = active(track(i));
        if (p == nullptr) continue;
        for (const Region& r : p->regions) {
            if (r.position < sel_.start || r.end() > sel_.end) continue;
            for (const Id member : unit_of(snapshot(), r.id)) add(member);
        }
    }
    return out;
}

namespace {

// The members that replace `gone` on `p` by copies muted or not. `renamed`
// collects each old id with its new one.
void remute(const Playlist& p, const std::vector<Id>& gone, bool mute,
            const std::function<Id()>& next, std::vector<Member>& out, std::map<Id, Id>& renamed) {
    const auto replaced = [&gone](Id id) {
        return std::find(gone.begin(), gone.end(), id) != gone.end();
    };
    for (const Region& r : p.regions) {
        if (replaced(r.id)) out.push_back(RemoveRegion{p.id, r.id});
    }
    std::map<Id, std::vector<ClipGroupMember>> groups;
    for (const Region& r : p.regions) {
        if (!replaced(r.id)) continue;
        Region copy = r;
        copy.id = renamed[r.id] = next();
        copy.mute = mute;
        // A group is named by one of its members, which has just been
        // renamed: it is made again below, once they are all back.
        copy.clip_group = 0;
        copy.loop = 0;
        if (r.clip_group != 0) groups[r.clip_group].push_back({copy.id, r.loop});
        out.push_back(PlaceRegion{p.id, std::move(copy), kNoId});
    }
    for (Crossfade x : p.crossfades) {
        if (!replaced(x.left) && !replaced(x.right)) continue;
        if (replaced(x.left)) x.left = renamed[x.left];
        if (replaced(x.right)) x.right = renamed[x.right];
        out.push_back(SetCrossfade{p.id, x});
    }
    for (auto& [old, members] : groups) {
        SetClipGroup g;
        g.playlist = p.id;
        g.group = renamed.count(old) != 0 ? renamed[old] : members.front().region;
        g.members = std::move(members);
        out.push_back(std::move(g));
    }
}

}  // namespace

bool EditController::toggle_clip_mute(std::string& why) {
    const std::vector<Id> clips = clips_in_hand();
    if (clips.empty()) {
        why = "select a clip, or a range that covers whole clips, to mute; nothing was muted";
        return false;
    }
    // One of them still sounding: all go silent, as track mute does.
    bool mute = false;
    std::map<int, std::vector<Id>> rows;
    for (const Id id : clips) {
        const TrackEdit* t = nullptr;
        const Region* r = find_region(snapshot(), id, &t);
        mute = mute || !r->mute;
        rows[track_index(snapshot(), t->id)].push_back(id);
    }
    const char* done = mute ? "muted" : "unmuted";
    std::vector<Member> members;
    std::map<Id, Id> renamed;
    for (const auto& [row, ids] : rows) {
        if (refuses_frozen(row, done, why)) return false;
        // Only the clips whose state changes are replaced; a clip group is
        // named by a member, so a group goes whole.
        std::vector<Id> change;
        for (const Id id : ids) {
            const Region* r = find_region(snapshot(), id);
            if (r->mute != mute || r->clip_group != 0) change.push_back(id);
        }
        remute(*active(track(row)), change, mute, [this]() { return doc_.reserve_id(); }, members,
               renamed);
    }
    const Selection before = sel_;
    if (!submit_compound(std::move(members), mute ? "Mute Clip" : "Unmute Clip", done, why)) {
        return false;
    }
    if (before.region == kNoId) return true;   // a range stays a range
    const auto now = [&renamed](Id id) {
        const auto it = renamed.find(id);
        return it != renamed.end() ? it->second : id;
    };
    std::vector<Id> set;
    for (const Id id : before.picking() ? before.objects : std::vector<Id>{before.region}) {
        if (find_region(snapshot(), now(id)) != nullptr) set.push_back(now(id));
    }
    set_picks(set, now(before.region), before.track);
    return true;
}

}  // namespace sonora::ui
