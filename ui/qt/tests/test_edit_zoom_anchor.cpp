// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which pixel Zoom holds still (ADR-0374): the centre of the track area by
// default, the selection or playhead by preference, the pointer for
// Ctrl+wheel; the left edge pins at 0 and says so.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "edit_controller.h"
#include "edit_zoom_anchor.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define OK(cond)                                                                 \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

constexpr Frames kSec = 48000;

Snapshot session() {
    Snapshot s = make_empty_session(2, 48000);
    auto pool = std::make_shared<SourcePool>();
    Source take;
    take.id = 100;
    take.length = 60 * kSec;
    pool->sources.push_back(take);
    s.sources = pool;
    s.next_id = 101;
    auto edit = std::make_shared<EditState>(*s.edit);
    auto t = std::make_shared<TrackEdit>(*edit->tracks[0]);
    auto p = std::make_shared<Playlist>(*t->playlists[0]);
    Region a;
    a.id = 10;
    a.name = "A";
    a.position = 0;
    a.length = 60 * kSec;
    a.channels = {{100, 0}};
    p->regions = {a};
    t->playlists[0] = p;
    edit->tracks[0] = t;
    s.edit = edit;
    return s;
}

// Zoom in then out keeps the centre frame; at scroll 0 zooming out pins.
int test_centre() {
    for (const double fpp : {1.0, 100.0, 1000.0, 10000.0}) {
        for (const double where : {0.0, 0.5, 0.99}) {
            ModelDocument doc(session());
            EditController c(doc);
            c.set_viewport(1000, 300);
            c.zoom_by(fpp / c.view().fpp, 500);
            c.set_insertion(3 * kSec);   // an insertion point elsewhere must not matter
            c.scroll_to_frame(where * 60.0 * kSec);
            const double start = c.view().scroll;
            const Frames mid = c.view().frame_at(500);
            c.zoom_in();
            OK(std::abs(c.view().frame_at(500) - mid) <= 1);
            c.zoom_out();
            OK(std::abs(c.view().frame_at(500) - mid) <= 1);
            OK(std::abs(c.view().scroll - start) <= c.view().fpp);
        }
    }
    // At the session start the left edge pins; the centre moves only by that.
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.scroll_to_frame(0);
    const double fpp = c.view().fpp;
    c.zoom_out();
    OK(c.view().scroll == 0.0);
    OK(std::abs(c.view().frame_at(500) - 500 * 2 * fpp) <= 1);
    return 0;
}

int test_preference() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.set_zoom_anchor(ZoomAnchor::SelectionOrPlayhead);
    c.set_insertion(2 * kSec);   // x = 80
    c.zoom_in();
    OK(std::abs(c.view().x_of(2 * kSec) - 80.0) < 1e-6);
    c.zoom_out();
    // A range: its middle.
    c.select_range(0, 4 * kSec, 8 * kSec);
    const double x = c.view().x_of(6 * kSec);
    c.zoom_in();
    OK(std::abs(c.view().x_of(6 * kSec) - x) < 1e-6);
    c.zoom_out();
    // Rolling: the playhead, when it is on screen.
    c.note_transport(true, 5 * kSec);
    const double px = c.view().x_of(5 * kSec);
    c.zoom_in();
    OK(std::abs(c.view().x_of(5 * kSec) - px) < 1e-6);
    c.zoom_out();
    // Off screen: the centre.
    c.note_transport(true, 50 * kSec);
    const Frames mid = c.view().frame_at(500);
    c.zoom_in();
    OK(std::abs(c.view().frame_at(500) - mid) <= 1);
    return 0;
}

// Ctrl+wheel and the Zoomer anchor on the pointer, past the session end too.
int test_pointer() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.scroll_to_frame(70.0 * kSec);   // past the end of the 60 s session
    const Frames under = c.view().frame_at(800);
    c.zoom_by(0.5, 800);
    OK(std::abs(c.view().frame_at(800) - under) <= 1);
    c.zoom_by(2.0, 800);
    OK(std::abs(c.view().frame_at(800) - under) <= 1);
    return 0;
}

int test_anchor_function() {
    ViewState v;
    v.width = 1000;
    Selection s;
    OK(zoom_anchor_x(v, s, ZoomAnchor::Centre, true, 0) == 500.0);
    OK(std::string(zoom_anchor_name(ZoomAnchor::Centre)) == "Centre");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (test_centre() || test_preference() || test_pointer() || test_anchor_function()) return 1;
    std::printf("zoom anchor: ok\n");
    return 0;
}
