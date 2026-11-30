// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track heights in the Edit window (ADR-0106), through the window itself:
//   - a row's lower edge drags it to any height, held between mini and
//     extreme; a double-click on the edge is medium;
//   - the row's height is the header's and the timeline's: the rows below
//     start where it ends;
//   - the header adapts: at mini and small one row, the name beside R I S M,
//     no chip and nothing overlapping; at extreme the fader as well;
//   - the header's height button opens the named heights; a click sizes that
//     track, a Ctrl-click every track;
//   - the small buttons of a header say what they are.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>

#include "clarity_rig.h"
#include "track_row_geometry.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

QQuickItem* header(ClarityRig& r, int i) { return named(r.root, k("trackHeader") + QString::number(i)); }
bool near(double a, double b) { return std::fabs(a - b) < 0.6; }
bool overlap(const QRectF& a, const QRectF& b) {
    const QRectF i = a.intersected(b);
    return i.width() > 0.6 && i.height() > 0.6;
}

void drag_edge(ClarityRig& r, int track, int by) {
    QQuickItem* edge = named(r.root, k("trackHeightEdge") + QString::number(track));
    const QPoint from = centre(edge);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, from + QPoint(0, by / 2));
    QTest::mouseMove(&r.view, from + QPoint(0, by));
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, from + QPoint(0, by));
    r.polish();
}

int heights() {
    ClarityRig r(4);
    CHECK(r.open("edit", 1280, 900));
    const double base = r.session.controller().view().track_height;
    QQuickItem* h0 = header(r, 0);
    QQuickItem* h1 = header(r, 1);
    CHECK(h0 != nullptr && h1 != nullptr && near(h0->height(), base) && near(h1->y() - h0->y(), base));
    // The edge is there to be dragged (without it, nothing below can be asked).
    CHECK(named(r.root, k("trackHeightEdge0")) != nullptr && named(r.root, k("trackHeightEdge1")) != nullptr);

    // The lower edge: any height, and the row below follows.
    drag_edge(r, 0, 40);
    CHECK(near(h0->height(), base + 40));
    CHECK(near(h1->y() - h0->y(), base + 40));
    const QVariantList rows = r.session.trackRows();
    CHECK(near(rows.at(1).toMap().value(k("top")).toDouble(), base + 40));   // what the timeline draws by
    // Held at the limits, however far the hand goes.
    drag_edge(r, 0, -2000);
    CHECK(near(h0->height(), base * kMinRowScale));
    drag_edge(r, 0, 3000);
    CHECK(near(h0->height(), base * kMaxRowScale));
    // A double-click on the edge is medium again.
    QTest::mouseDClick(&r.view, Qt::LeftButton, {}, centre(named(r.root, k("trackHeightEdge0"))));
    r.polish();
    CHECK(near(h0->height(), base));

    // Mini: one row, the name beside R I S M, nothing cut and nothing on top of another.
    std::string why;
    for (const char* preset : {"mini", "small"}) {
        CHECK(r.views.model.setHeight(1, preset, why));
        r.polish();
        QQuickItem* name = named(r.root, k("trackName1"));
        QQuickItem* arm = named(r.root, k("arm1"));
        QQuickItem* mute = named(r.root, k("editMute1"));
        CHECK(name != nullptr && arm != nullptr && mute != nullptr && h1->property("compact").toBool());
        const QRectF row = rect_in(r.root, h1), n = rect_in(r.root, name), a = rect_in(r.root, arm),
                     m = rect_in(r.root, mute);
        CHECK(n.width() > 40 && !overlap(n, a) && n.right() <= a.left() + 0.6);
        for (const QRectF& each : {n, a, m}) CHECK(each.top() >= row.top() - 0.6 && each.bottom() <= row.bottom() + 0.6);
        CHECK(!named(r.root, k("editAutoMode1"))->isVisible() && !named(r.root, k("playlistSelector1"))->isVisible());
        CHECK(!named(r.root, k("trackHeightButton1"))->isVisible());
    }
    CHECK(r.views.model.setHeight(1, "medium", why));
    r.polish();
    CHECK(!h1->property("compact").toBool() && named(r.root, k("editAutoMode1"))->isVisible());

    // The height button opens the named heights; a click sizes that track.
    QQuickItem* button = named(r.root, k("trackHeightButton2"));
    QQuickItem* menu = named(r.root, k("trackHeightMenu"));
    CHECK(button != nullptr && button->isVisible() && menu != nullptr && !menu->isVisible());
    // The button sits under the name row's buttons, never over them.
    for (const char* above : {"autolanes2", "playlistSelector2", "takes2"}) {
        QQuickItem* other = named(r.root, k(above));
        if (other != nullptr && other->isVisible() && other->width() > 0) {
            CHECK(!overlap(rect_in(r.root, button), rect_in(r.root, other)));
        }
    }
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(button));
    r.polish();
    CHECK(menu->isVisible() && menu->property("current").toString() == k("medium"));
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(named(menu, k("trackHeight_jumbo"))));
    r.polish();
    CHECK(!menu->isVisible() && near(header(r, 2)->height(), base * height_scale(TrackHeight::Jumbo)));
    CHECK(near(h0->height(), base));
    // At jumbo and taller the header has its fader without being asked.
    CHECK(named(r.root, k("headerFader2"))->isVisible() && !named(r.root, k("headerFader0"))->isVisible());

    // ... and its pan, the Mix strip's own control under another name.
    QQuickItem* pan = named(r.root, k("headerPan2"));
    CHECK(pan != nullptr && pan->isVisible() && named(pan, k("headerPanArea2")) != nullptr);
    CHECK(!named(r.root, k("headerPan0"))->isVisible());
    CHECK(rect_in(r.root, pan).bottom() <= rect_in(r.root, header(r, 2)).bottom() + 0.6);
    CHECK(rect_in(r.root, pan).top() >= rect_in(r.root, named(r.root, k("headerFader2"))).bottom() - 0.6);

    // A tall row discloses its automation lanes with it; made small, they go.
    const auto shown = [&](int i) { return r.session.trackRows().at(i).toMap().value(k("shown")).toBool(); };
    CHECK(shown(2) && !shown(0));
    CHECK(r.views.model.setHeight(2, "medium", why));
    r.polish();
    CHECK(!shown(2));
    // Lanes the operator opened stay open through tall and back.
    r.session.toggleAutolanes(0);
    r.polish();
    CHECK(shown(0));
    CHECK(r.views.model.setHeight(0, "jumbo", why));
    r.polish();
    CHECK(shown(0));
    CHECK(r.views.model.setHeight(0, "medium", why));
    r.polish();
    CHECK(shown(0));
    r.session.toggleAutolanes(0);
    r.polish();
    CHECK(!shown(0));
    // Lanes the operator closed on a tall row stay closed there, and open again when asked.
    CHECK(r.views.model.setHeight(2, "jumbo", why));
    r.polish();
    CHECK(shown(2));
    r.session.toggleAutolanes(2);
    r.polish();
    CHECK(!shown(2));
    CHECK(r.views.model.setHeight(2, "extreme", why));
    r.polish();
    CHECK(!shown(2));
    r.session.toggleAutolanes(2);
    r.polish();
    CHECK(shown(2));
    CHECK(r.views.model.setHeight(2, "jumbo", why));
    r.polish();

    // Ctrl-click on a height: every track.
    QTest::mouseClick(&r.view, Qt::RightButton, {}, centre(named(r.root, k("trackHeightEdge0"))));
    r.polish();
    CHECK(menu->isVisible() && menu->property("track").toInt() == 0);
    QTest::mouseClick(&r.view, Qt::LeftButton, Qt::ControlModifier, centre(named(menu, k("trackHeight_large"))));
    r.polish();
    for (int i = 0; i < 4; ++i) CHECK(near(header(r, i)->height(), base * height_scale(TrackHeight::Large)));

    // The one-letter buttons say what they are.
    CHECK(named(r.root, k("editInput0"))->property("tip").toString().startsWith(k("Input monitor")));
    CHECK(named(r.root, k("editSolo0"))->property("tip").toString().startsWith(k("Solo")));
    CHECK(named(r.root, k("arm0"))->property("tipDelay").toInt() >= 500);

    // Fit: the selected tracks share the track area and come to its top.
    CHECK(r.session.controller().select_tracks({2, 3}));
    r.settle();
    CHECK(r.router.local().dispatch("track.height_fit", CommandContext{}) == DispatchResult::Ok);
    r.polish();
    CHECK(near(header(r, 2)->y(), 0.0));
    CHECK(near(header(r, 2)->height(), header(r, 3)->height()) && header(r, 2)->height() > base);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (heights()) return 1;
    std::printf("edit track heights: ok\n");
    return 0;
}
