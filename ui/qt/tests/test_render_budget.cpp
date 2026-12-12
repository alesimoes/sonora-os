// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0377 §1-2: what the Edit window rebuilds for each thing the operator
// does, as counts (render_counters.h), on a 24-track demo session. Never a
// time: polishes run through QQuickItem::ensurePolished(), not a frame timer,
// so the bounds hold on any machine. Prints the counts it measured, which are
// the numbers the PR quotes.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <algorithm>
#include <cstdio>

#include "peak_source.h"
#include "render_counters.h"
#include "scene_item.h"
#include "session_model.h"
#include "timeline_document.h"

using namespace sonora::ui;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            return 1;                                                              \
        }                                                                          \
    } while (0)

namespace {

struct Tally {
    uint64_t polishes, rebuilds, wave_rebuilds, wave_columns, peak_calls;
    uint64_t timeline_content, ruler_content;
    int frames;
};

int frames = 0;

Tally now() {
    RenderCounters& c = render_counters();
    return {c.polishes.load(),
            c.content_rebuilds.load(),
            c.wave_rebuilds.load(),
            c.wave_columns.load(),
            c.peak_calls.load(),
            c.by_class[TimelineItem::staticMetaObject.className()].content,
            c.by_class[RulerItem::staticMetaObject.className()].content,
            frames};
}

Tally since(const Tally& a) {
    const Tally b = now();
    return {b.polishes - a.polishes,         b.rebuilds - a.rebuilds,
            b.wave_rebuilds - a.wave_rebuilds, b.wave_columns - a.wave_columns,
            b.peak_calls - a.peak_calls,     b.timeline_content - a.timeline_content,
            b.ruler_content - a.ruler_content, b.frames - a.frames};
}

void print(const char* what, const Tally& t) {
    std::printf("%-26s polishes %4llu  timeline %3llu  rulers %3llu  wave builds %3llu  "
                "wave columns %7llu  peak calls %5llu  frames %d\n",
                what, static_cast<unsigned long long>(t.polishes),
                static_cast<unsigned long long>(t.timeline_content),
                static_cast<unsigned long long>(t.ruler_content),
                static_cast<unsigned long long>(t.wave_rebuilds),
                static_cast<unsigned long long>(t.wave_columns),
                static_cast<unsigned long long>(t.peak_calls), t.frames);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    QQuickWindow window;
    window.resize(1600, 1000);
    QObject::connect(&window, &QQuickWindow::frameSwapped, [] { ++frames; });

    ModelDocument doc(make_demo_session(24, 48000));
    const SyntheticPeakSource peaks(48000, 120.0);
    SessionModel session(doc, peaks, false);
    auto* ruler = new RulerItem(window.contentItem());
    ruler->setSize(QSizeF(1500, 24));
    auto* ruler2 = new RulerItem(window.contentItem());
    ruler2->setFormat(1);
    ruler2->setY(24);
    ruler2->setSize(QSizeF(1500, 24));
    auto* timeline = new TimelineItem(window.contentItem());
    timeline->setY(48);
    timeline->setSize(QSizeF(1500, 900));
    ruler->setSession(&session);
    ruler2->setSession(&session);
    timeline->setSession(&session);
    window.show();
    const auto polish = [&] {
        QCoreApplication::processEvents();
        ruler->ensurePolished();
        ruler2->ensurePolished();
        timeline->ensurePolished();
    };
    polish();

    // The cost of a whole rebuild: what every click cost before ADR-0377.
    Tally t0 = now();
    timeline->markContentDirty();
    polish();
    const Tally full = since(t0);
    print("full timeline rebuild", full);
    CHECK(full.wave_columns > 10000);  // 24 tracks of stereo regions at 1500 px

    // A click on a region selects it: decor only, no waveform, no ruler.
    const EditController& ctl = session.controller();
    const auto& regions = ctl.snapshot().edit->tracks[0]->playlists[0]->regions;
    CHECK(!regions.empty());
    const double rx = std::max(0.0, ctl.view().x_of(regions[0].position)) + 30;
    const double ry = ctl.view().y_of_track(0) + ctl.view().row_h(0) * 0.75;
    t0 = now();
    session.press(rx, ry);
    session.release(rx, ry);
    polish();
    const Tally click = since(t0);
    print("click on a region", click);
    CHECK(ctl.selection().region == regions[0].id);
    CHECK(click.timeline_content == 1);
    CHECK(click.wave_rebuilds == 0 && click.wave_columns == 0 && click.peak_calls == 0);
    CHECK(click.ruler_content == 0);

    // One scroll step: each item rebuilt once, the waves once.
    t0 = now();
    session.wheel(700, 0, -120, true, false);
    polish();
    const Tally scroll = since(t0);
    print("one scroll step", scroll);
    CHECK(scroll.timeline_content == 1 && scroll.wave_rebuilds == 1);
    CHECK(scroll.ruler_content == 2);
    CHECK(scroll.wave_columns <= full.wave_columns * 2);

    // One Ctrl+wheel zoom step: the same.
    t0 = now();
    session.wheel(700, 0, 120, false, true);
    polish();
    const Tally zoom = since(t0);
    print("one zoom step", zoom);
    CHECK(zoom.timeline_content == 1 && zoom.wave_rebuilds == 1 && zoom.ruler_content == 2);

    // Idle: 100 turns of the event loop rebuild nothing and draw no frame.
    // (ensurePolished() calls updatePolish() whether or not anything is
    // dirty, so the polish count itself is not the measure; rebuilds are.)
    polish();
    t0 = now();
    for (int i = 0; i < 100; ++i) polish();
    const Tally idle = since(t0);
    print("idle, 100 turns", idle);
    CHECK(idle.rebuilds == 0 && idle.wave_columns == 0 && idle.frames == 0);

    // A drag of ten moves: at most a rebuild a move, plus press and release;
    // the rulers never.
    const double dx = std::max(0.0, ctl.view().x_of(regions[0].position)) + 30;
    t0 = now();
    session.press(dx, ry);
    polish();
    for (int i = 1; i <= 10; ++i) {
        session.drag(dx + 4 * i, ry);
        polish();
    }
    session.release(dx + 40, ry);
    polish();
    const Tally drag = since(t0);
    print("drag of 10 moves", drag);
    CHECK(drag.timeline_content <= 12);
    CHECK(drag.ruler_content <= 2);  // each ruler once: the drop is a new revision
    std::printf("ui_render_budget: ok\n");
    return 0;
}
