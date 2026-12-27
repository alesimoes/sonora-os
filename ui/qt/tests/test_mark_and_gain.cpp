// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0387 sections 6 and 7. The clip gain line in the hand: a clip, a range
// alone, the picks, one undo step each, and a click or a sideways drag on the
// line doing what it did without it. The marked point: a moved clip caught by
// its start or its grab point, Ctrl and Alt together placing it freely, and
// what SessionModel says for the guide lines.
#include <QCoreApplication>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "clip_gain_geometry.h"
#include "edit_controller.h"
#include "model_access.h"
#include "peak_source.h"
#include "session_model.h"
#include "timeline_document.h"
#include "timeline_scene.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;
constexpr Frames kBar = 96000;

// Two mono tracks, one clip [kBar, 3 * kBar) on each, ids 10 and 20.
Snapshot two_clips() {
    Snapshot s = make_empty_session(2, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source mono;
    mono.id = 100;
    mono.path = "Audio Files/Mono.wav";
    mono.length = 40 * kBar;
    pool->sources = {mono};
    s.sources = pool;
    s.next_id = 2000;
    auto edit = std::make_shared<EditState>(*s.edit);
    for (std::size_t row = 0; row < 2; ++row) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[row]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        Region r;
        r.id = 10 * (row + 1);
        r.name = "R";
        r.position = kBar;
        r.length = 2 * kBar;
        r.source_offset = kBar;
        r.channels.push_back({100, 0});
        p->regions = {r};
        t->playlists[0] = p;
        edit->tracks[row] = t;
    }
    s.edit = edit;
    return s;
}

struct Rig {
    ModelDocument doc{two_clips()};
    EditController c{doc};
    std::string why;
    Rig() {
        c.set_viewport(1000, 400);
        c.set_mode(EditMode::Slip);
        c.set_tool(Tool::Smart);
        c.set_gain_lines(true);
    }
    const std::vector<Region>& regions(std::size_t row) const {
        return active_playlist(doc.snapshot().edit->tracks[row].get())->regions;
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
    double x(Frames f) const { return c.view().x_of(f); }
    ClipGainArea area(int row) const { return clip_gain_area(c.view().y_of_track(row), c.view().row_h(row)); }
    double body(int row) const { return c.view().y_of_track(row) + c.view().row_h(row) * 0.85; }
    bool drag(double x0, double y0, double x1, double y1) {
        if (!c.press(x0, y0, why)) return false;
        c.move(x1, y1);
        return c.release(x1, y1, why);
    }
};

int a_clip_by_its_line() {
    Rig r;
    CHECK(r.area(0).grips());
    const double at = r.x(2 * kBar), y0 = r.area(0).y_of(0.0);
    const std::size_t depth = r.depth();
    CHECK(r.c.press(at, y0, r.why));
    r.c.move(at, r.area(0).y_of(6.0));
    CHECK(r.c.drag().kind == Drag::Kind::ClipGain && std::fabs(r.c.drag().gain_db - 6.0f) < 0.06f);
    CHECK(r.regions(0)[0].gain_db == 0.0f);   // until the drop
    // The value beside the pointer.
    Scene scene;
    SyntheticPeakSource peaks{kRate, 120.0};
    build_timeline_scene(r.doc.snapshot(), r.c.view(), r.c.selection(), r.c.drag(), false,
                         GridValue::Bar, peaks, scene);
    bool says = false;
    for (const SceneLabel& l : scene.labels) says = says || l.text == "+6.0 dB";
    CHECK(says);
    CHECK(r.c.release(at, r.area(0).y_of(6.0), r.why));
    CHECK(std::fabs(r.regions(0)[0].gain_db - 6.0f) < 0.06f && r.regions(1)[0].gain_db == 0.0f);
    CHECK(r.depth() == depth + 1);
    CHECK(r.c.undo(r.why) && r.regions(0)[0].gain_db == 0.0f);
    return 0;
}

int a_range_alone() {
    Rig r;
    const Frames a = kBar + kBar / 2, b = 2 * kBar;
    r.c.select_range(0, a, b, 1);
    const std::size_t depth = r.depth();
    const double at = r.x((a + b) / 2);
    CHECK(r.drag(at, r.area(0).y_of(0.0), at, r.area(0).y_of(-6.0)));
    const Region& now = r.regions(0)[0];
    CHECK(r.depth() == depth + 1 && r.regions(0).size() == 1);
    CHECK(now.gain_db == 0.0f && !now.gain_line.empty());
    CHECK(std::fabs(EditController::clip_line_db_at(now, (a + b) / 2) + 6.0f) < 0.2f);
    CHECK(std::fabs(EditController::clip_line_db_at(now, kBar + 100)) < 0.01f);
    CHECK(std::fabs(EditController::clip_line_db_at(now, 3 * kBar - 100)) < 0.01f);
    CHECK(r.regions(1)[0].gain_line.empty());
    return 0;
}

int not_the_line_s_gestures() {
    Rig r;
    const double at = r.x(2 * kBar), y0 = r.area(0).y_of(0.0);
    // A click in the clip's upper half puts the insertion point there.
    CHECK(r.drag(at, y0, at, y0));
    CHECK(r.c.selection().region == kNoId && r.c.selection().insertion == r.c.view().frame_at(at));
    // Sideways: a time range.
    CHECK(r.drag(at, y0, at + 40, y0));
    CHECK(r.c.selection().has_range() && r.c.selection().region == kNoId);
    CHECK(r.regions(0)[0].gain_db == 0.0f && r.depth() == 0);
    // Lines off: no grip.
    r.c.clear_selection();
    r.c.set_gain_lines(false);
    CHECK(r.c.press(at, y0, r.why) && r.c.drag().kind != Drag::Kind::ClipGain);
    r.c.cancel_drag();
    return 0;
}

int the_mark_catches_a_clip() {
    Rig r;
    const double reach = r.c.view().fpp;   // one pixel, in frames
    const double at = r.x(2 * kBar);
    // By its start, from 5 px short of the mark.
    const Frames mark = 4 * kBar + 137;
    r.c.set_mark(mark);
    double dx = r.x(mark) - r.x(kBar) - 5;
    CHECK(r.c.press(at, r.body(0), r.why));
    r.c.move(at + dx, r.body(0));
    CHECK(r.c.drag().caught == Drag::Caught::Start);
    CHECK(r.c.release(at + dx, r.body(0), r.why) && r.regions(0)[0].position == mark);
    // Taken off the mark by 4 px, it goes.
    const double from = r.x(mark + kBar);
    CHECK(r.drag(from, r.body(0), from + 4, r.body(0)));
    CHECK(std::fabs(static_cast<double>(r.regions(0)[0].position - mark) - 4 * reach) <= reach);

    // By the point it was grabbed at.
    Rig g;
    g.c.set_mark(mark);
    const double held = g.x(2 * kBar);
    dx = g.x(mark) - held + 3;
    const Frames grabbed = g.c.view().frame_at(held);
    CHECK(g.c.press(held, g.body(0), g.why));
    g.c.move(held + dx, g.body(0));
    CHECK(g.c.drag().caught == Drag::Caught::Grab);
    CHECK(g.c.release(held + dx, g.body(0), g.why));
    CHECK(g.regions(0)[0].position == mark - (grabbed - kBar));

    // Ctrl and Alt together: where the pointer puts it, and no copy.
    Rig f;
    f.c.set_mark(mark);
    dx = f.x(mark) - f.x(kBar) - 5;
    CHECK(f.c.press(at, f.body(0), f.why));
    f.c.set_free_values(true);
    f.c.set_drag_keys(true, false);
    f.c.move(at + dx, f.body(0));
    CHECK(f.c.drag().caught == Drag::Caught::None && !f.c.drag().copy);
    CHECK(f.c.release(at + dx, f.body(0), f.why));
    CHECK(f.regions(0).size() == 1 && f.regions(0)[0].position != mark);
    CHECK(std::fabs(static_cast<double>(mark - f.regions(0)[0].position) - 5 * reach) <= 2 * reach);

    // A range by its own start, not that of the clip it was pressed on.
    Rig s;
    s.c.set_mark(mark);
    const Frames a = kBar + kBar / 2;
    s.c.select_range(0, a, 2 * kBar + kBar / 2, 1);
    dx = s.x(mark) - s.x(a) - 5;
    CHECK(s.c.press(at, s.body(0), s.why));
    s.c.move(at + dx, s.body(0));
    CHECK(s.c.drag().range && s.c.drag().caught == Drag::Caught::Start);
    CHECK(s.c.release(at + dx, s.body(0), s.why) && s.c.selection().start == mark);

    // Another session has no mark.
    f.c.document_replaced();
    CHECK(!f.c.mark());
    return 0;
}

int the_guides() {
    ModelDocument doc(two_clips());
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel s(doc, peaks, true);
    s.setViewport(1000, 400);
    CHECK(s.clipGainLine());
    CHECK(!s.guides()[QStringLiteral("markOn")].toBool());
    s.rulerClick(300);
    CHECK(s.guides()[QStringLiteral("markOn")].toBool());
    const double x = s.guides()[QStringLiteral("markX")].toDouble();
    CHECK(std::fabs(x - 300) <= 1.0 || s.controller().mode() == EditMode::Grid);
    // A clip in the hand: the mark stays, its start and time show; then they go.
    const EditController& c = s.controller();
    s.controller().set_tool(Tool::Grab);
    const double at = c.view().x_of(2 * kBar), y = c.view().row_h(0) * 0.85;
    s.press(at, y);
    s.drag(at + 60, y);
    CHECK(s.guides()[QStringLiteral("startOn")].toBool() && s.guides()[QStringLiteral("markOn")].toBool());
    CHECK(!s.guides()[QStringLiteral("startText")].toString().isEmpty());
    s.release(at + 60, y);
    CHECK(!s.guides()[QStringLiteral("startOn")].toBool());
    CHECK(s.guides()[QStringLiteral("markX")].toDouble() == x);
    s.setClipGainLine(false);
    CHECK(!s.clipGainLine());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (a_clip_by_its_line() || a_range_alone() || not_the_line_s_gestures() ||
        the_mark_catches_a_clip() || the_guides()) {
        return 1;
    }
    std::printf("mark and gain: ok\n");
    return 0;
}
