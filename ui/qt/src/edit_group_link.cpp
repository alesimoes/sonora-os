// SPDX-License-Identifier: GPL-3.0-or-later
//
// What an Edit group links on the timeline (ADR-0287 section 2): a time
// selection on one member covers them all, and a clip selected on one selects
// the clips that start and end with it on the others. The edits then act on
// what is selected, as they do on tracks and clips picked by hand, so each is
// one undo step. A member whose clip lies elsewhere is left alone and named.
#include <algorithm>
#include <iterator>

#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "sonora/model/groups.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

template <typename T>
bool contains(const std::vector<T>& all, const T& one) {
    return std::find(all.begin(), all.end(), one) != all.end();
}

const Region* twin_of(const Playlist& p, const Region& r) {
    for (const Region& o : p.regions) {
        if (o.position == r.position && o.end() == r.end()) return &o;
    }
    return nullptr;
}

template <typename T>
void add_playlist(MemberRef m, std::vector<Id>& out) {
    if (const T* op = m.get_if<T>()) out.push_back(op->playlist);
}

// The playlist whose clips or fades `m` changes, if it is such an edit.
void edited_playlist(MemberRef m, std::vector<Id>& out) {
    add_playlist<PlaceRegion>(m, out);
    add_playlist<MoveRegion>(m, out);
    add_playlist<TrimRegion>(m, out);
    add_playlist<SplitRegion>(m, out);
    add_playlist<RemoveRegion>(m, out);
    add_playlist<ShiftRegions>(m, out);
    add_playlist<SetFade>(m, out);
    add_playlist<SetCrossfade>(m, out);
    add_playlist<RemoveCrossfade>(m, out);
    add_playlist<SetRegionGain>(m, out);
}

std::vector<Id> edited_playlists(const Operation& op) {
    std::vector<Id> out;
    if (const Compound* c = op.get_if<Compound>()) {
        for (const Member& m : c->ops) edited_playlist(MemberRef(m), out);
    } else {
        edited_playlist(MemberRef(op), out);
    }
    return out;
}

void add_sentence(std::string& note, const std::vector<std::string>& tracks, const char* what) {
    if (tracks.empty()) return;
    note += std::string(note.empty() ? "" : ". ") + "Edit group: " + spoken_list(tracks) +
            (tracks.size() == 1 ? " was " : " were ") + what;
}

}  // namespace

std::vector<int> EditController::linked_rows(std::vector<int> rows) const {
    const std::size_t given = rows.size();
    for (std::size_t i = 0; i < given; ++i) {
        const TrackEdit* t = track(rows[i]);
        if (t == nullptr) continue;
        for (const Id peer : group_peers(*snapshot().edit, t->id, kGroupEdit)) {
            const int row = track_index(snapshot(), peer);
            // A track without audio has nothing these edits can change, and
            // would refuse a fade or a trim for the whole group.
            if (active(track(row)) != nullptr) rows.push_back(row);
        }
    }
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    return rows;
}

std::vector<Id> EditController::linked_regions(Id region) const {
    std::vector<Id> out{region};
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snapshot(), region, &t);
    if (r == nullptr) return out;
    for (const Id peer : group_peers(*snapshot().edit, t->id, kGroupEdit)) {
        const Playlist* p = active(track(track_index(snapshot(), peer)));
        const Region* twin = p != nullptr ? twin_of(*p, *r) : nullptr;
        if (twin != nullptr) out.push_back(twin->id);
    }
    return out;
}

std::vector<Id> EditController::linked_unit(Id region) const {
    std::vector<Id> out = unit_of(snapshot(), region);
    const std::vector<Id> unit = out;
    for (const Id member : unit) {
        for (const Id linked : linked_regions(member)) {
            for (const Id id : unit_of(snapshot(), linked)) {
                if (!contains(out, id)) out.push_back(id);
            }
        }
    }
    return out;
}

bool EditController::linked_only(const Selection& s) const {
    if (!s.picking()) return false;
    const std::vector<Id> unit = linked_unit(s.region);
    if (unit.size() <= unit_of(snapshot(), s.region).size()) return false;
    const std::vector<Id> picks = live_picks(s);
    return picks.size() == unit.size() &&
           std::all_of(picks.begin(), picks.end(), [&unit](Id id) { return contains(unit, id); });
}

std::vector<int> EditController::selected_region_rows() const {
    std::vector<int> out;
    const std::vector<Id> ids =
        linked_only() ? linked_regions(sel_.region) : std::vector<Id>{sel_.region};
    for (const Id id : ids) {
        const TrackEdit* t = nullptr;
        if (find_region(snapshot(), id, &t) != nullptr) out.push_back(track_index(snapshot(), t->id));
    }
    std::sort(out.begin(), out.end());
    return out;
}

void EditController::link_picks() {
    if (sel_.region == kNoId) return;
    std::vector<Id> unit = linked_unit(sel_.region);
    if (unit.size() > unit_of(snapshot(), sel_.region).size()) sel_.objects = std::move(unit);
}

void EditController::set_rows(const std::vector<int>& rows) {
    if (rows.empty()) return;
    const int count = static_cast<int>(rows.size());
    const bool run = rows.back() - rows.front() + 1 == count;
    sel_.track = rows.front();
    sel_.tracks = run ? count : 1;
    sel_.picked = run ? std::vector<int>{} : rows;
    sel_.lead = -1;
    sel_.chosen.clear();
}

void EditController::keep_choice(const std::vector<int>& rows) {
    const std::vector<int> all = selected_tracks();
    if (rows.empty() || rows.size() >= all.size() ||
        !std::includes(all.begin(), all.end(), rows.begin(), rows.end())) {
        return;
    }
    sel_.chosen = rows;
    sel_.lead = rows.size() == 1 ? rows.front() : -1;
}

void EditController::link_rows(int lead) {
    if (sel_.region != kNoId || sel_.autolane >= 0) return;
    const std::vector<int> rows = selected_tracks(), mine = chosen_tracks();
    // Tracks already selected stay, one whose group was suspended since included.
    std::vector<int> linked = linked_rows(mine);
    linked.insert(linked.end(), rows.begin(), rows.end());
    std::sort(linked.begin(), linked.end());
    linked.erase(std::unique(linked.begin(), linked.end()), linked.end());
    if (linked != rows) set_rows(linked);
    keep_choice(mine);
    // Tracks dragged over by hand keep the topmost as their one track.
    const bool one_group = linked.size() > 1 && linked == linked_rows({lead});
    sel_.lead = one_group && contains(mine, lead) ? lead : -1;
}

std::vector<int> EditController::chosen_tracks() const {
    std::vector<int> rows = selected_tracks();
    std::vector<int> mine;
    std::set_intersection(rows.begin(), rows.end(), sel_.chosen.begin(), sel_.chosen.end(),
                          std::back_inserter(mine));
    return mine.empty() ? rows : mine;
}

EditController::TrackRun EditController::chosen_run() const {
    const std::vector<int> rows = chosen_tracks();
    if (rows.empty()) return {sel_.track, 1};
    const int count = static_cast<int>(rows.size());
    return {rows.front(), rows.back() - rows.front() + 1 == count ? count : 1};
}

int EditController::lead_track() const {
    const std::vector<int> mine = chosen_tracks();
    if (mine.empty()) return sel_.track;
    return contains(mine, sel_.lead) ? sel_.lead : mine.front();
}

void EditController::forget_object_picks() {
    if (!picks_tool() && !linked_only()) sel_.objects.clear();
}

std::string EditController::link_note(const Operation& op) const {
    const std::vector<Id> edited = edited_playlists(op);
    if (edited.empty()) return {};
    const TrackEdit* own = track(sel_.track);
    const Region* r = sel_.region != kNoId ? find_region(snapshot(), sel_.region, &own) : nullptr;
    if (active(own) == nullptr || !contains(edited, active(own)->id)) return {};
    refresh_rows();
    std::vector<std::string> apart, alone, hidden;
    for (const Id peer : group_peers(*snapshot().edit, own->id, kGroupEdit)) {
        const int row = track_index(snapshot(), peer);
        const TrackEdit* t = track(row);
        const Playlist* p = active(t);
        if (p == nullptr) continue;
        if (contains(edited, p->id)) {
            if (view_.row_hidden(row)) hidden.push_back(t->name);
            continue;
        }
        // A range reaches every member; only a clip can miss one.
        if (r == nullptr) continue;
        const bool under = std::any_of(p->regions.begin(), p->regions.end(), [r](const Region& o) {
            return o.position < r->end() && o.end() > r->position;
        });
        if (under) (twin_of(*p, *r) != nullptr ? alone : apart).push_back(t->name);
    }
    std::string note;
    add_sentence(note, apart, "left alone: no clip there starts and ends with the edited one");
    add_sentence(note, alone, "left alone: this edit reached the selected clip only");
    add_sentence(note, hidden, "edited too, though hidden");
    return note;
}

std::string EditController::take_follow_notice() {
    std::string out = std::exchange(follow_notice_, std::string());
    const std::string link = std::exchange(link_notice_, std::string());
    if (!link.empty()) out += (out.empty() ? "" : ". ") + link;
    return out;
}

}  // namespace sonora::ui
