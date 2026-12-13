// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session the multi-clip tests share: track 0 holds clips 10 [1, 2) and
// 11 [3, 4) bars, track 1 clip 20 [1, 2), track 2 clip 30 [2.25, 2.5) and
// track 3 one long clip 40 [1, 6). A clip is told apart by its source offset.
#pragma once

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

inline constexpr uint32_t kRate = 48000;
inline constexpr Frames kBar = 96000;

inline Frames origin_of(Id id) { return static_cast<Frames>(id) * 1000; }

inline Region rig_region(Id id, Frames at, Frames length) {
    Region r;
    r.id = id;
    r.name = "R";
    r.position = at;
    r.length = length;
    r.source_offset = origin_of(id);
    r.channels.push_back({100, 0});
    return r;
}

// `frozen` names a track whose playlist is a Track Freeze's, -1 none.
inline Snapshot rig_session(int frozen = -1) {
    Snapshot s = make_empty_session(4, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source mono;
    mono.id = 100;
    mono.path = "Audio Files/Mono.wav";
    mono.length = 40 * kBar;
    pool->sources = {mono};
    s.sources = pool;
    s.next_id = 2000;
    auto edit = std::make_shared<EditState>(*s.edit);
    const std::vector<std::vector<Region>> rows = {
        {rig_region(10, kBar, kBar), rig_region(11, 3 * kBar, kBar)},
        {rig_region(20, kBar, kBar)},
        {rig_region(30, 2 * kBar + kBar / 4, kBar / 4)},
        {rig_region(40, kBar, 5 * kBar)}};
    for (std::size_t row = 0; row < rows.size(); ++row) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[row]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        p->regions = rows[row];
        if (static_cast<int>(row) == frozen) p->freeze = PlaylistFreeze{};
        t->playlists[0] = p;
        edit->tracks[row] = t;
    }
    s.edit = edit;
    return s;
}

struct Rig {
    ModelDocument doc;
    EditController c{doc};
    std::string why;
    explicit Rig(Tool tool = Tool::Smart, GrabMode grab = GrabMode::Time, int frozen = -1)
        : doc(rig_session(frozen)) {
        c.set_viewport(1000, 700);
        c.set_mode(EditMode::Slip);
        c.set_grab_mode(grab);
        c.set_tool(tool);
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
    const Playlist& playlist(int row) const {
        return *active_playlist(doc.snapshot().edit->tracks[static_cast<std::size_t>(row)].get());
    }
    // The regions of `row` sorted by position.
    std::vector<Region> on(int row) const {
        std::vector<Region> rs = playlist(row).regions;
        std::sort(rs.begin(), rs.end(),
                  [](const Region& a, const Region& b) { return a.position < b.position; });
        return rs;
    }
    // Whether `row` holds a region of `id`'s audio starting at `at`.
    bool at(int row, Id id, Frames at_) const {
        for (const Region& r : playlist(row).regions) {
            if (r.position == at_ && r.source_offset == origin_of(id)) return true;
        }
        return false;
    }
    // The clips drawn as picked, or the selected one alone.
    std::vector<Id> picks() const {
        std::vector<Id> out = c.selection().objects;
        if (out.empty() && c.selection().region != kNoId) out = {c.selection().region};
        std::sort(out.begin(), out.end());
        return out;
    }
    double x(Frames f) const { return c.view().x_of(f); }
    // The lower half of a track: the Smart Tool's clip body.
    double y(int row) const { return c.view().y_of_track(row) + c.view().track_height * 0.75; }
    void keys(bool ctrl, bool shift, bool alt = false) {
        c.set_free_values(ctrl);
        c.set_drag_keys(alt, shift);
    }
    bool drag(Frames from, int from_row, Frames to, int to_row, bool ctrl = false,
              bool shift = false) {
        keys(ctrl, shift);
        bool ok = c.press(x(from), y(from_row), why);
        if (ok) {
            c.move(x(to), y(to_row));
            ok = c.release(x(to), y(to_row), why);
        }
        keys(false, false);
        return ok;
    }
    bool click(Frames at_, int row, bool ctrl = false, bool shift = false) {
        return drag(at_, row, at_, row, ctrl, shift);
    }
};

// Mid-clip points to click.
inline constexpr Frames kIn10 = kBar + kBar / 2;
inline constexpr Frames kIn11 = 3 * kBar + kBar / 2;
inline constexpr Frames kIn20 = kIn10;
