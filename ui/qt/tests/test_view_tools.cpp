// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Zoomer and Scrubber bound into the Edit controller (ADR-0219): the
// tool switch, a zoom drag that changes the view only, a scrub that moves
// the playhead, and a session that stays as it was.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <string>
#include <memory>

#include "edit_controller.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define OK(cond)                                                              \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                         \
        }                                                                     \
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

int test_tools() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    OK(std::string(tool_name(Tool::Zoomer)) == "Zoomer");
    OK(std::string(tool_name(Tool::Scrubber)) == "Scrubber");
    OK(!c.view_press(10, 10));  // Smart is no view tool
    c.set_tool(Tool::Zoomer);
    OK(c.is_view_tool());
    return 0;
}

int test_zoom() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.set_tool(Tool::Zoomer);
    const uint64_t rev = doc.snapshot().revision;
    const double fpp = c.view().fpp;

    OK(c.view_press(100, 20));
    c.view_move(300, 80, 1000);
    double a, b, x1, y1;
    OK(c.zoom_box(a, b, x1, y1) && x1 == 300);
    OK(c.view_release(300, 80, false));
    OK(c.view().fpp < fpp);
    OK(!c.zoom_box(a, b, x1, y1));

    const double zoomed = c.view().fpp;
    c.view_press(500, 50);
    c.view_release(500, 50, true);  // Alt-click zooms out
    OK(c.view().fpp > zoomed);
    OK(doc.snapshot().revision == rev);
    return 0;
}

// A click near or past the session end keeps the frame under the pointer
// (ADR-0374); the old fit clamped the window to the session and moved it.
int test_zoom_past_end() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.set_tool(Tool::Zoomer);
    c.scroll_to_frame(59.0 * kSec);
    for (const bool out : {false, true}) {
        const Frames under = c.view().frame_at(700);
        c.view_press(700, 20);
        OK(c.view_release(700, 20, out));
        OK(std::abs(c.view().frame_at(700) - under) <= 1);
    }
    return 0;
}

int test_scrub() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.set_tool(Tool::Scrubber);
    Frames at = -1;
    double speed = 99;
    c.set_locator([&](Frames f) { at = f; });
    c.set_auditioner([&](double s) { speed = s; });
    const uint64_t rev = doc.snapshot().revision;

    OK(c.view_press(100, 10));
    OK(at == c.view().frame_at(100));
    c.view_move(400, 10, 100000);
    OK(at == c.view().frame_at(400));
    OK(speed != 0.0 && std::abs(speed) <= 4.0);
    c.view_release(400, 10, false);
    OK(speed == 0.0);
    OK(doc.snapshot().revision == rev);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (test_tools() || test_zoom() || test_zoom_past_end() || test_scrub()) return 1;
    std::printf("view tools: ok\n");
    return 0;
}
