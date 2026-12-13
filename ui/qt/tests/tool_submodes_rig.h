// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session and helpers the Trim and Grabber sub-mode tests share
// (ADR-0376): three tracks with one clip each and a controller to drag on.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "peak_source.h"
#include "session_model.h"
#include "sonora/api/elastic.h"
#include "timeline_document.h"
#include "timeline_scene.h"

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
// 1200 frames a pixel: the region [kBar, 3 * kBar) is x 80..240.
inline constexpr double kFpp = 1200.0;

inline Region make_region(Id id, Frames at, Frames length) {
    Region r;
    r.id = id;
    r.name = "R";
    r.position = at;
    r.length = length;
    r.channels.push_back({100, 0});
    return r;
}

// Tracks 0..2 each hold one clip [kBar, 3 * kBar) (ids 10, 20, 30);
// `frozen` makes track 2's playlist a Track Freeze's.
inline Snapshot rig_session(bool frozen) {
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
    for (int row = 0; row < 3; ++row) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[static_cast<std::size_t>(row)]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        p->regions = {make_region(10 * (row + 1), kBar, 2 * kBar)};
        if (frozen && row == 2) p->freeze = PlaylistFreeze{};
        t->playlists[0] = p;
        edit->tracks[static_cast<std::size_t>(row)] = t;
    }
    s.edit = edit;
    return s;
}

struct Rig {
    ModelDocument doc;
    SyntheticPeakSource peaks{kRate, 120.0};
    SessionModel session{doc, peaks, true};
    EditController& c = session.controller();
    std::string why;
    std::vector<std::pair<std::string, std::string>> sent;
    std::vector<std::string> caps{api::kCapabilityElastic};
    QStringList held;

    explicit Rig(bool frozen = false) : doc(rig_session(frozen)) {
        c.set_viewport(1000, 700);
        c.set_mode(EditMode::Slip);
        c.set_stretch_link(
            [this](const std::string& cmd, const std::string& arg) { sent.push_back({cmd, arg}); },
            [this]() { return &caps; });
        QObject::connect(&session, &SessionModel::heldNotice, &session,
                         [this](const QString& t) { held << t; });
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
    const Playlist& playlist(int row) const {
        return *active_playlist(doc.snapshot().edit->tracks[static_cast<std::size_t>(row)].get());
    }
    double y(int row) const { return c.view().y_of_track(row) + c.view().track_height * 0.75; }
    double x(Frames f) const { return c.view().x_of(f); }
    bool drag(double from_x, double to_x, int row = 0) {
        if (!c.press(from_x, y(row), why)) return false;
        c.move(to_x, y(row));
        return c.release(to_x, y(row), why);
    }
};

inline std::vector<Region> by_position(const Playlist& p) {
    std::vector<Region> rs = p.regions;
    std::sort(rs.begin(), rs.end(),
              [](const Region& a, const Region& b) { return a.position < b.position; });
    return rs;
}

// Whether the scene draws a clip body from x0 to x1 (pixels).
inline bool body_drawn(const Rig& r, double x0, double x1) {
    Scene scene;
    build_timeline_scene(r.c.snapshot(), r.c.view(), r.c.selection(), r.c.drag(), false,
                         r.c.grid(), r.peaks, scene);
    for (const SceneRect& q : scene.flat()) {  // a held region is drawn in `top` (ADR-0377)
        if (std::abs(q.x - x0) < 3 && std::abs(q.x + q.w - x1) < 3 && q.h > 20) return true;
    }
    return false;
}
