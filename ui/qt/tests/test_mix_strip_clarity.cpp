// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a Mix strip says about itself:
//   - the fader's scale has a tick at the slot for unity, level with where
//     the taper puts 0 dB, so the numbers read as the fader's;
//   - the gain readout carries its unit, and loses it while a value is typed;
//   - R, I, S and M are wider than they were, say what they are after a
//     rest, and the strip under the pointer rises over its neighbours so the
//     tooltip is not cut;
//   - an empty insert slot, and an empty send slot, answers the pointer: it
//     lights and says what a click does;
//   - the section captions have their pixel of air;
//   - the open insert panel starts under the window's own row of buttons.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>

#include "clarity_rig.h"
#include "scenes/faceplate_catalog.h"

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

api::PluginInfo plain() {
    api::PluginInfo p = facecat::entry("x", "Plain", {facecat::knob("gain", "Gain", -12.0f, 12.0f, 0.0f, "dB", "")},
                                       false);
    p.id = "urn:other:plain";
    return p;
}

int strip() {
    ClarityRig r(3, {plain()});
    CHECK(r.open("mix"));

    // Unity: a tick at the slot, where the taper puts 0 dB.
    QQuickItem* zone = named(r.root, k("faderZone0"));
    CHECK(zone != nullptr);
    QQuickItem* unity = named(zone, k("faderUnityTick"));
    CHECK(unity != nullptr && unity->isVisible() && unity->width() >= 8);
    const double cap = zone->property("capH").toDouble(), travel = zone->property("travel").toDouble();
    const double want = cap / 2 + (1 - r.session.faderPosition(0.0)) * travel;
    CHECK(std::fabs(unity->mapToItem(zone, QPointF(0, 0.5)).y() - want) < 1.0);

    // The readout names its unit; not while a value is being typed.
    QQuickItem* unit = named(r.root, k("gainUnit0"));
    QQuickItem* value = named(r.root, k("gainValue0"));
    CHECK(unit != nullptr && value != nullptr && unit->isVisible() && unit->property("text").toString() == k("dB"));
    CHECK(value->property("text").toString().indexOf(k("dB")) < 0);   // the typed text stays a number
    CHECK(QTest::qWaitForWindowActive(&r.view));
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(value));
    QCoreApplication::processEvents();
    CHECK(value->property("editing").toBool() && !unit->isVisible());
    QTest::keyClick(&r.view, Qt::Key_Escape);
    QCoreApplication::processEvents();
    CHECK(unit->isVisible());

    // R I S M: wider, and they say what they are, after a rest.
    QQuickItem* solo = named(r.root, k("solo0"));
    QQuickItem* mute = named(r.root, k("mute0"));
    CHECK(solo != nullptr && mute != nullptr && solo->width() > 18.5);
    CHECK(solo->property("tip").toString().startsWith(k("Solo")) && solo->property("tipDelay").toInt() >= 500);
    CHECK(mute->property("tip").toString().startsWith(k("Mute")));
    // The strip under the pointer rises, so its tooltip is over the next strip.
    QQuickItem* strip0 = zone->parentItem();
    CHECK(strip0->z() == 0);
    QTest::mouseMove(&r.view, centre(solo));
    QCoreApplication::processEvents();
    CHECK(solo->property("hovered").toBool() && strip0->z() > 0);
    QTest::mouseMove(&r.view, centre(zone));
    QCoreApplication::processEvents();
    CHECK(strip0->z() == 0);

    // An empty slot answers the pointer and says what a click does.
    QQuickItem* slot = named(r.root, k("insert_0_1"));
    CHECK(slot != nullptr && !slot->property("present").toBool());
    CHECK(slot->property("emptyHint").toString() == k("+ Insert B"));
    const QColor rest = slot->property("color").value<QColor>();
    QTest::mouseMove(&r.view, centre(slot));
    QCoreApplication::processEvents();
    CHECK(slot->property("color").value<QColor>() != rest);
    QTest::mouseMove(&r.view, centre(zone));
    QCoreApplication::processEvents();

    // An empty send slot does the same, in its own words.
    QQuickItem* send = named(r.root, k("send_0_1"));
    CHECK(send != nullptr && send->isVisible() && !send->property("present").toBool());
    CHECK(send->property("emptyHint").toString() == k("+ Send B"));
    const QColor send_rest = send->property("color").value<QColor>();
    const QColor send_edge = send->property("border").value<QObject*>()->property("color").value<QColor>();
    QTest::mouseMove(&r.view, centre(send) + QPoint(1, 0));
    QTest::mouseMove(&r.view, centre(send));
    QCoreApplication::processEvents();
    CHECK(send->property("color").value<QColor>() != send_rest);
    CHECK(send->property("border").value<QObject*>()->property("color").value<QColor>() != send_edge);
    QTest::mouseMove(&r.view, centre(zone));

    // The captions stand clear of their rule.
    QQuickItem* caption = named(r.root, k("insertsHeader0"));
    CHECK(caption != nullptr && caption->height() >= 10);

    // The panel starts under the window's own buttons, which stay in reach.
    r.show_panel(0);
    QQuickItem* panel = named(r.root, k("insertPanel"));
    QQuickItem* views = named(r.root, k("viewControls"));
    CHECK(panel != nullptr && panel->isVisible() && views != nullptr);
    CHECK(rect_in(r.root, panel).top() >= rect_in(r.root, views).bottom() - 0.6);
    // A button of that row still takes its click with the panel open.
    QQuickItem* io = named(r.root, k("viewIO"));
    const bool was = r.mixer.property("showIO").toBool();
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(io));
    QCoreApplication::processEvents();
    CHECK(r.mixer.property("showIO").toBool() != was && r.inserts.panelOpen());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (strip()) return 1;
    std::printf("mix strip clarity: ok\n");
    return 0;
}
