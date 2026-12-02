// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks window's frame, over a stand-in for the Edit window that
// counts what reaches it. Open, nothing the pointer does over the window
// gets through: not the wheel, not a left press, not a middle press and drag
// (the Edit window's middle-drag pan), on the sheet or beside it. The sheet
// moves by its title bar and resizes by its corner, clamped to the window
// and never below its minimum; the drums panel and its lists take the room
// it gains; and the size holds across a close and reopen.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <QWheelEvent>
#include <cmath>
#include <cstdio>

#include "edit_controller.h"
#include "register_types.h"
#include "sync_tracks_controller.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

// What sits under the window in the shell: a surface that takes every
// button and the wheel, and the Edit window's middle-drag pan.
const char* const kScene = R"(
import QtQuick
import Sonora
Item {
    id: root
    width: 1600
    height: 1000
    required property var ctl
    property int presses: 0
    property int wheels: 0
    property int pans: 0
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: root.presses++
        onWheel: (w) => root.wheels++
    }
    MiddleDragPan { anchors.fill: parent; onMoved: root.pans++ }
    SyncTracksWindow { objectName: "stw"; controller: root.ctl }
}
)";

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

QPoint centre(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}

void wheel(QQuickView& view, QPoint at) {
    QWheelEvent e(QPointF(at), QPointF(view.mapToGlobal(at)), QPoint(), QPoint(0, 120), Qt::NoButton,
                  Qt::NoModifier, Qt::NoScrollPhase, false);
    QGuiApplication::sendEvent(&view, &e);
}

void drag(QQuickView& view, Qt::MouseButton button, QPoint from, QPoint by) {
    QTest::mousePress(&view, button, Qt::NoModifier, from);
    QTest::mouseMove(&view, from + by / 2);
    QTest::mouseMove(&view, from + by);
    QTest::mouseRelease(&view, button, Qt::NoModifier, from + by);
}

bool near(double a, double b) { return std::fabs(a - b) < 2.0; }

struct Counts {
    QObject* root;
    int presses() const { return root->property("presses").toInt(); }
    int wheels() const { return root->property("wheels").toInt(); }
    int pans() const { return root->property("pans").toInt(); }
};

int run() {
    ModelDocument doc{make_empty_session(3, 48000)};
    EditController edit{doc};
    SyncTracksController c{edit, SyncTracksController::Hooks{}};

    QQuickView view;
    view.engine()->addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent component(view.engine());
    component.setData(kScene, QUrl(QStringLiteral("qrc:/sonora/qml/SyncFrameTest.qml")));
    for (const auto& e : component.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    QObject* made = component.createWithInitialProperties(
        {{QStringLiteral("ctl"), QVariant::fromValue(static_cast<QObject*>(&c))}});
    auto* root = qobject_cast<QQuickItem*>(made);
    CHECK(root != nullptr);
    if (root == nullptr) return 1;
    view.setContent(QUrl(), &component, root);
    view.resize(1600, 1000);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    Counts under{root};

    // Closed: the stand-in hears the wheel and a press, so the checks below
    // are about the window and not a rig that delivers nothing.
    wheel(view, QPoint(20, 20));
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(20, 20));
    CHECK(under.wheels() == 1 && under.presses() == 1);

    QQuickItem* stw = named(root, QStringLiteral("stw"));
    CHECK(stw != nullptr);
    if (stw == nullptr) return 1;
    QMetaObject::invokeMethod(stw, "show");
    c.drums().setAlignDrums(true);
    QCoreApplication::processEvents();
    QQuickItem* sheet = named(stw, QStringLiteral("stSheet"));
    QQuickItem* panel = named(stw, QStringLiteral("stDrumsPanel"));
    QQuickItem* kit = named(stw, QStringLiteral("stKitList"));
    QQuickItem* title = named(stw, QStringLiteral("stTitleBar"));
    QQuickItem* corner = named(stw, QStringLiteral("sheetGripCorner"));
    CHECK(sheet && panel && kit && title && corner);
    if (!(sheet && panel && kit && title && corner)) return 1;
    CHECK(panel->isVisible());

    // Open: nothing reaches what is underneath, on the sheet or beside it.
    const QPoint beside(20, 20);
    const QPoint on_sheet = centre(sheet);
    const QPoint on_kit = centre(kit);
    for (const QPoint at : {beside, on_sheet, on_kit}) {
        wheel(view, at);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, at);
        drag(view, Qt::MiddleButton, at, QPoint(120, 40));
    }
    CHECK(under.wheels() == 1);
    CHECK(under.presses() == 1);
    CHECK(under.pans() == 0);

    // The title bar moves it; the size stays automatic.
    const double x0 = sheet->x();
    const double y0 = sheet->y();
    const double w0 = sheet->width();
    const double h0 = sheet->height();
    const QPoint grab = title->mapToScene(QPointF(40, title->height() / 2)).toPoint();
    drag(view, Qt::LeftButton, grab, QPoint(-100, -50));
    CHECK(near(sheet->x(), x0 - 100) && near(sheet->y(), y0 - 50));
    CHECK(near(sheet->width(), w0) && near(sheet->height(), h0));

    // The corner resizes it, and the drums panel and its kit list take the room.
    const double panel0 = panel->height();
    const double kit0 = kit->width();
    drag(view, Qt::LeftButton, centre(corner), QPoint(150, 100));
    CHECK(near(sheet->width(), w0 + 150) && near(sheet->height(), h0 + 100));
    CHECK(panel->height() > panel0 + 90);
    CHECK(kit->width() > kit0 + 20);

    // Clamped to the window, and never below the minimum. The pointer stays
    // inside the view (QTest drops events outside it); the grip's centre
    // sits inside the sheet's corner, so the window's own corner is past it.
    drag(view, Qt::LeftButton, centre(corner), QPoint(1599, 999) - centre(corner));
    CHECK(near(sheet->x() + sheet->width(), 1600) && near(sheet->y() + sheet->height(), 1000));
    drag(view, Qt::LeftButton, centre(corner), QPoint(0, 0) - centre(corner));
    CHECK(near(sheet->width(), 760) && near(sheet->height(), 400));
    drag(view, Qt::LeftButton, centre(corner), QPoint(300, 200));
    const double w1 = sheet->width();
    const double h1 = sheet->height();
    CHECK(w1 > 1000 && h1 > 550);

    // Closed and reopened, it keeps its place and size.
    QMetaObject::invokeMethod(stw, "close");
    QMetaObject::invokeMethod(stw, "show");
    QCoreApplication::processEvents();
    CHECK(near(sheet->width(), w1) && near(sheet->height(), h1));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    const int r = run();
    if (failures) std::fprintf(stderr, "%d check(s) failed\n", failures);
    return (r || failures) ? 1 : 0;
}
