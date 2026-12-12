// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit track header's data side (ui.usability_pass_1, group E): a stereo
// region draws its waveform as two lanes from Medium height and one lane
// below it, and the track list's Header chips are per session and refuse a
// name they do not know.
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <string>

#include "edit_controller.h"
#include "peak_source.h"
#include "timeline_document.h"
#include "timeline_scene.h"
#include "track_view_model.h"
#include "track_views.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::model;

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                             \
        }                                                                         \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;

// The demo session with every region of every track given a second channel,
// as a stereo take is.
Snapshot stereo_session() {
    Snapshot snap = make_demo_session(1, kRate);
    auto edit = std::make_shared<EditState>(*snap.edit);
    for (auto& track : edit->tracks) {
        auto t = std::make_shared<TrackEdit>(*track);
        t->channels = 2;
        for (auto& pl : t->playlists) {
            auto p = std::make_shared<Playlist>(*pl);
            for (Region& r : p->regions) {
                if (!r.channels.empty()) r.channels.push_back({r.channels[0].source, 1});
            }
            pl = p;
        }
        track = t;
    }
    snap.edit = edit;
    return snap;
}

// The waveform columns drawn at `height`: rectangles one pixel wide.
std::size_t columns(const Snapshot& snap, double height) {
    ModelDocument doc(snap);
    EditController c(doc);
    SyntheticPeakSource peaks(kRate, 120.0);
    c.set_viewport(1200, 400);
    c.set_track_height(height);
    Scene s;
    build_timeline_scene(doc.snapshot(), c.view(), c.selection(), Drag{}, false, GridValue{}, peaks, s);
    std::size_t n = 0;
    for (const SceneRect& r : s.flat()) n += (r.w == 1.0f && r.h > 1.0f) ? 1 : 0;
    return n;
}

int two_lanes() {
    const Snapshot stereo = stereo_session();
    const Snapshot mono = make_demo_session(1, kRate);
    const std::size_t one = columns(mono, 96), two = columns(stereo, 96);
    CHECK(one > 0);
    // A lane a channel: twice the columns for the same regions.
    CHECK(two > one + one / 2);
    // Small height keeps one lane, so a stereo track costs what a mono one does.
    CHECK(columns(stereo, 36) == columns(mono, 36));
    return 0;
}

// What the second lane costs at edit-48-tracks: the scene build, mono against
// stereo, printed and never asserted (no test depends on the clock).
int frame_cost() {
    Snapshot mono = make_demo_session(48, kRate);
    Snapshot stereo = mono;
    auto edit = std::make_shared<EditState>(*mono.edit);
    for (auto& track : edit->tracks) {
        auto t = std::make_shared<TrackEdit>(*track);
        t->channels = 2;
        for (auto& pl : t->playlists) {
            auto p = std::make_shared<Playlist>(*pl);
            for (Region& r : p->regions) {
                if (!r.channels.empty()) r.channels.push_back({r.channels[0].source, 1});
            }
            pl = p;
        }
        track = t;
    }
    stereo.edit = edit;
    const auto time_us = [](const Snapshot& snap) {
        ModelDocument doc(snap);
        EditController c(doc);
        SyntheticPeakSource peaks(kRate, 120.0);
        c.set_viewport(1600, 3000);
        c.set_track_height(64);
        Scene s;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; ++i) {
            s = Scene{};
            build_timeline_scene(doc.snapshot(), c.view(), c.selection(), Drag{}, false, GridValue{},
                                 peaks, s);
        }
        const auto t1 = std::chrono::steady_clock::now();
        return std::chrono::duration<double, std::micro>(t1 - t0).count() / 20;
    };
    std::printf("scene build, 48 tracks: mono %.0f us, stereo %.0f us\n", time_us(mono), time_us(stereo));
    return 0;
}

struct World {
    std::string session = "one";
    TrackViewSource source() {
        return {[this] { return session; }, [] { return 2; },
                [](int i) { return std::uint64_t(100 + i); },
                [](int i) { return "Track " + std::to_string(i); }, [](int) { return false; }};
    }
};

int header_views() {
    World w;
    FakeTrackViewStore st;
    TrackViewModel m(st, w.source());
    // I/O is on at first, so a Medium header keeps the chips it had.
    CHECK(m.headerViews() == 1);
    CHECK(m.toggleHeaderView("inserts") && m.toggleHeaderView("fader"));
    CHECK(m.headerViews() == (1 | 2 | 8));
    CHECK(m.toggleHeaderView("io") && m.headerViews() == (2 | 8));
    // A name that is not a view is refused, held, and changes nothing.
    CHECK(!m.toggleHeaderView("pan") && m.headerViews() == (2 | 8));
    CHECK(!m.notice().isEmpty());
    // Another session starts from its own views, never from the last one's.
    w.session = "two";
    CHECK(m.headerViews() == 1);
    return 0;
}

}  // namespace

int main() { return two_lanes() || frame_cost() || header_views(); }
