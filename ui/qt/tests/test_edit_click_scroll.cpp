// SPDX-License-Identifier: GPL-3.0-or-later
//
// A click never scrolls (ADR-0374): every tool x mode x transport state x
// zoom level, pressed, released and double-clicked on a region, an empty
// lane, the ruler, a track header and a marker, leaves scroll and scroll_y
// where they were. When it does not, view_log() names the cause.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "edit_controller.h"
#include "marker_views.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

namespace {

constexpr Frames kSec = 48000;
constexpr int kTracks = 12;

Snapshot session() {
    Snapshot s = make_empty_session(kTracks, 48000);
    auto pool = std::make_shared<SourcePool>();
    Source take;
    take.id = 100;
    take.length = 120 * kSec;
    pool->sources.push_back(take);
    s.sources = pool;
    s.next_id = 101;
    auto edit = std::make_shared<EditState>(*s.edit);
    for (int i = 0; i < kTracks; i += 3) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[i]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        Region a;
        a.id = static_cast<Id>(10 + i);
        a.name = "A";
        a.position = 10 * kSec;
        a.length = 60 * kSec;
        a.channels = {{100, 0}};
        p->regions = {a};
        t->playlists[0] = p;
        edit->tracks[i] = t;
    }
    s.edit = edit;
    return s;
}

struct Click {
    const char* what;
    double x, y;
};

int fails = 0;

void report(const char* what, const EditController& c, double scroll, double scroll_y,
            const std::string& ctx) {
    ++fails;
    std::fprintf(stderr, "FAIL %s [%s]: scroll %.1f -> %.1f, scroll_y %.1f -> %.1f; causes:", what,
                 ctx.c_str(), scroll, c.view().scroll, scroll_y, c.view().scroll_y);
    for (const auto& e : c.view_log()) std::fprintf(stderr, " %s", view_cause_name(e.cause));
    std::fprintf(stderr, "\n");
}

// One interaction, as the window sends it, with the transport ticks that
// follow it (rolling: the playhead is `playhead`, on screen).
void interact(EditController& c, const Click& k, bool rolling, Frames playhead) {
    std::string why;
    c.note_transport(rolling, playhead);
    for (int round = 0; round < 2; ++round) {   // the second round is the double click
        c.press(k.x, k.y, why);
        c.release(k.x, k.y, why);
        if (rolling) c.follow(playhead);
    }
}

void run_matrix(const char* tool_name_, Tool tool, EditMode mode, bool rolling, double fpp) {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.set_locator([](Frames) {});
    c.set_tool(tool);
    c.set_mode(mode);
    c.zoom_by(fpp / c.view().fpp, 500);
    c.scroll_to_frame(30.0 * kSec);
    c.scroll_by(0, 150);
    const Frames mid = c.view().frame_at(500);
    std::string why;
    c.add_marker("m", EditController::MarkerPlace{mid + static_cast<Frames>(100 * fpp), 0}, why);
    const Frames playhead = c.view().frame_at(300);
    const Click clicks[] = {{"region", 500, 72.0 * 3 - 150 + 30},
                            {"empty lane", 500, 72.0 * 4 - 150 + 30},
                            {"empty lane, far right", 990, 72.0 * 5 - 150 + 30},
                            {"top edge", 500, 1},
                            {"bottom edge", 500, 299}};
    for (const Click& k : clicks) {
        c.clear_view_log();
        const double sc = c.view().scroll, sy = c.view().scroll_y;
        interact(c, k, rolling, playhead);
        const std::string ctx = std::string(tool_name_) + "/" + edit_mode_name(mode) + "/" +
                                (rolling ? "rolling" : "stopped") +
                                "/fpp " + std::to_string(fpp);
        if (c.view().scroll != sc || c.view().scroll_y != sy) report(k.what, c, sc, sy, ctx);
    }
    // The ruler, a track header, a marker recall: all on screen.
    c.clear_view_log();
    const double sc = c.view().scroll, sy = c.view().scroll_y;
    c.set_insertion(mid);
    c.select_track(5);
    c.select_track(2);
    if (!c.markers().markers.empty()) c.recall_marker(c.markers().markers.front().id, why);
    if (c.view().scroll != sc || c.view().scroll_y != sy) {
        report("ruler/header/marker", c, sc, sy, std::string(tool_name_) + " " + std::to_string(fpp));
    }
}

// A locate moved the view; the snapshot still names the old playhead, which
// is now off screen. Following it would page back and undo the click.
void stale_follow() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.set_locator([](Frames) {});
    const Frames old_playhead = c.view().frame_at(300);
    c.note_transport(true, old_playhead);
    c.locate_to(90 * kSec);
    const double moved = c.view().scroll;
    c.clear_view_log();
    c.follow(old_playhead);
    c.follow(old_playhead);
    if (c.view().scroll != moved) report("stale follow after a locate", c, moved, 0, "rolling");
    c.follow(90 * kSec + 4800);   // the transport arrives: nothing to do either
    if (c.view().scroll != moved) report("fresh follow after a locate", c, moved, 0, "rolling");
}

// A viewport squeezed for a moment (the sample panel, a hidden bar, a layout
// pass) and given back returns the lanes to where the operator had them.
void resize_keeps_rows() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.scroll_by(0, 150);
    const double before = c.view().scroll_y;
    c.set_viewport(1000, 220);   // the sample panel appears
    if (c.view().scroll_y != before) report("panel appears", c, 0, before, "resize");
    c.set_viewport(1000, 2000);  // a transient layout pass: everything fits
    c.set_viewport(1000, 300);
    if (c.view().scroll_y != before) report("transient tall viewport", c, 0, before, "resize");
}

// A marker's stored view holds against the old playhead while rolling, even
// when the marker was on screen and nothing had to be revealed.
void stored_view_recall_while_rolling() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.set_locator([](Frames) {});
    MarkerViews views;
    c.set_marker_views(&views, [](const std::vector<std::uint64_t>&) {});
    std::string why;
    c.add_marker("v", EditController::MarkerPlace{90 * kSec, 0}, why);
    const Id marker = c.markers().markers.front().id;
    c.scroll_to_frame(60.0 * kSec);
    const double stored = c.view().scroll;
    c.store_marker_view(marker, why);
    c.scroll_to_frame(85.0 * kSec);   // the marker is on screen
    const Frames old_playhead = c.view().frame_at(300);
    c.note_transport(true, old_playhead);
    c.recall_marker(marker, why);
    c.clear_view_log();
    c.follow(old_playhead);
    c.follow(old_playhead);
    if (c.view().scroll != stored) report("stored view while rolling", c, stored, 0, why);
}

// A row height change keeps one row still, with no lanes open (ADR-0374 §6).
void track_height_keeps_a_row() {
    for (const int selected : {3, 10}) {   // on screen; off screen
        ModelDocument doc(session());
        EditController c(doc);
        c.set_viewport(1000, 300);
        c.scroll_by(0, 150);
        c.select_track(selected);
        const int row = selected == 3 ? 3 : 2;   // else the top visible row
        const double before = c.view().y_of_track(row);
        c.set_track_height(120);
        if (std::abs(c.view().y_of_track(row) - before) > 0.5) {
            report("track height", c, 0, 150, "selected " + std::to_string(selected));
        }
    }
}

// A zoom made while a layout pass has squeezed the lanes to nothing does not
// overwrite where the operator had them.
void zoom_keeps_the_wish() {
    ModelDocument doc(session());
    EditController c(doc);
    c.set_viewport(1000, 300);
    c.scroll_by(0, 150);
    c.set_viewport(1000, 2000);
    c.zoom_in();
    c.scroll_to_frame(5.0 * kSec);
    c.set_viewport(1000, 300);
    if (c.view().scroll_y != 150) report("wish after zoom", c, 0, 150, "resize");
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    const std::pair<const char*, Tool> tools[] = {{"Smart", Tool::Smart},   {"Select", Tool::Select},
                                                   {"Grab", Tool::Grab},     {"Trim", Tool::Trim},
                                                   {"Pencil", Tool::Pencil}};
    for (const auto& t : tools)
        for (int m = 0; m < 4; ++m)
            for (const bool rolling : {false, true})
                for (const double fpp : {1.0, 100.0, 1000.0, 10000.0})
                    run_matrix(t.first, t.second, static_cast<EditMode>(m), rolling, fpp);
    stale_follow();
    resize_keeps_rows();
    stored_view_recall_while_rolling();
    track_height_keeps_a_row();
    zoom_keeps_the_wish();
    if (fails != 0) {
        std::fprintf(stderr, "%d click(s) scrolled the view\n", fails);
        return 1;
    }
    std::printf("click scroll: ok\n");
    return 0;
}
