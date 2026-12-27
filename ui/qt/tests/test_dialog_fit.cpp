// SPDX-License-Identifier: GPL-3.0-or-later
//
// Everything is reachable on a 1280x720 screen (DialogColumn.qml, InsertPanel):
//   - a dialog taller than its room keeps head and foot, scrolls the body and
//     is pulled up onto the screen; reopened it starts at the top;
//   - the Tracks list with thirty tracks reaches the last one;
//   - Preferences stays inside the window, and Escape closes it through the
//     key system, which is the only way Escape arrives;
//   - the insert panel's faceplate scrolls with its controls, and its width
//     handle still works under a faceplate;
//   - Split into Stems shows which method is chosen.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "clarity_rig.h"
#include "scenes/faceplate_catalog.h"
#include "window_escape.h"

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

constexpr double kEps = 1.0;

bool inside(const QRectF& a, const QRectF& b) {
    return a.left() >= b.left() - kEps && a.right() <= b.right() + kEps && a.top() >= b.top() - kEps &&
           a.bottom() <= b.bottom() + kEps;
}

void scroll_to_end(QQuickItem* flick) {
    flick->setProperty("contentY", std::max(0.0, flick->property("contentHeight").toDouble() - flick->height()));
}

// A component written here, resolved beside the shell's own.
std::unique_ptr<QObject> make(QQmlEngine& engine, const char* qml) {
    QQmlComponent comp(&engine);
    comp.setData(QByteArray(qml), QUrl(QStringLiteral("qrc:/sonora/qml/DialogFitHarness.qml")));
    std::unique_ptr<QObject> o(comp.create());
    if (!o) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    return o;
}

int a_tall_dialog_scrolls() {
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    auto o = make(engine, R"(
import QtQuick
import Sonora
Item {
    width: 1280; height: 720
    Item {
        id: box
        objectName: "box"
        y: 500; width: 400; height: frame.implicitHeight + 24
        DialogColumn {
            id: frame
            objectName: "frame"
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
            padding: 12
            room: box.parent
            mover: box
            head: Rectangle { width: 100; height: 22 }
            foot: Rectangle { objectName: "foot"; width: 100; height: 24 }
            Repeater {
                model: 40
                Rectangle { required property int index; objectName: "row" + index; width: 100; height: 40 }
            }
        }
    }
}
)");
    auto* root = qobject_cast<QQuickItem*>(o.get());
    CHECK(root != nullptr);
    QQuickView view;
    view.resize(1280, 720);
    root->setParentItem(view.contentItem());
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* box = named(root, k("box"));
    QQuickItem* frame = named(root, k("frame"));
    CHECK(box != nullptr && frame != nullptr);
    CHECK(QTest::qWaitFor([&]() { return box->y() + box->height() <= 720.0 && box->y() >= 0; }));
    CHECK(frame->property("overflows").toBool());
    QQuickItem* body = named(frame, k("dialogBody"));
    QQuickItem* foot = named(frame, k("foot"));
    CHECK(body != nullptr && foot != nullptr);
    CHECK(inside(rect_in(root, foot), rect_in(root, root)));
    QQuickItem* last = named(frame, k("row39"));
    CHECK(last != nullptr && !inside(rect_in(root, last), rect_in(root, body)));
    scroll_to_end(body);
    CHECK(inside(rect_in(root, last), rect_in(root, body)));
    frame->setVisible(false);
    frame->setVisible(true);
    CHECK(body->property("contentY").toDouble() == 0.0);
    root->setParentItem(nullptr);
    return 0;
}

int the_track_list_reaches_every_track() {
    ClarityRig r(30);
    r.view.setResizeMode(QQuickView::SizeRootObjectToView);
    CHECK(r.open("edit", 1280, 720));
    r.views.model.setProperty("open", true);
    r.polish();
    QQuickItem* list = named(r.root, k("trackListWindow"));
    CHECK(list != nullptr && list->isVisible());
    CHECK(QTest::qWaitFor([&]() { return inside(rect_in(r.root, list), rect_in(r.root, r.root)); }));
    QQuickItem* body = named(list, k("dialogBody"));
    QQuickItem* last = named(list, k("trackListRow29"));
    CHECK(body != nullptr && last != nullptr);
    scroll_to_end(body);
    CHECK(inside(rect_in(r.root, last), rect_in(r.root, body)));
    return 0;
}

int preferences_fits_and_escape_closes_it() {
    ClarityRig r;
    r.view.setResizeMode(QQuickView::SizeRootObjectToView);
    CHECK(r.open("mix", 1280, 720));
    r.shell.routeKeysFrom(&r.view);
    r.shell.setEscapeDismiss([&r]() { return dismiss_window(r.root) || r.inserts.dismissTopmost(); });
    CHECK(!dismiss_window(r.root));   // nothing open: the panel and the profile keep the key
    r.session.setPreferencesOpen(true);
    r.polish();
    QQuickItem* win = named(r.root, k("preferencesWindow"));
    CHECK(win != nullptr && win->isVisible());
    for (const char* tab : {"audio", "session", "display", "editing"}) {
        win->setProperty("tab", k(tab));
        r.polish();
        CHECK(QTest::qWaitFor([&]() { return inside(rect_in(r.root, win), rect_in(r.root, r.root)); }));
    }
    QTest::keyClick(&r.view, Qt::Key_Escape);
    CHECK(!r.session.preferencesOpen());
    return 0;
}

int the_faceplate_scrolls_with_its_controls() {
    api::PluginInfo tape = facecat::tape();
    api::PluginParam extra = facecat::knob("zz_extra", "Extra", 0.0f, 1.0f, 0.0f, "", "Extra");
    extra.index = static_cast<uint32_t>(tape.params.size());
    tape.params.push_back(extra);
    ClarityRig r(2, {tape});
    r.view.setResizeMode(QQuickView::SizeRootObjectToView);
    CHECK(r.open("mix", 1280, 720));
    r.show_panel(0);
    QQuickItem* flick = named(r.root, k("insertPanelFlick"));
    QQuickItem* plate = named(r.root, k("faceplate_tape"));
    QQuickItem* cell = named(r.root, k("param_zz_extra"));
    CHECK(flick != nullptr && plate != nullptr && cell != nullptr);
    bool scrolls = false;
    for (QQuickItem* p = plate->parentItem(); p != nullptr; p = p->parentItem()) scrolls = scrolls || p == flick;
    CHECK(scrolls);
    CHECK(flick->height() > 300.0);
    scroll_to_end(flick);
    r.polish();
    CHECK(inside(rect_in(r.root, cell), rect_in(r.root, flick)));

    QQuickItem* handle = named(r.root, k("insertPanelResize"));
    CHECK(handle != nullptr);
    QQuickItem* panel = handle->parentItem();
    const double wide = panel->width();
    const QPoint from = centre(handle);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, from + QPoint(100, 0));
    QTest::mouseMove(&r.view, from + QPoint(200, 0));
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, from + QPoint(200, 0));
    r.polish();
    CHECK(std::fabs(panel->width() - (wide - 200.0)) < 2.0);
    QTest::mouseDClick(&r.view, Qt::LeftButton, {}, centre(handle));
    r.polish();
    CHECK(std::fabs(panel->width() - wide) < 2.0);
    return 0;
}

int stems_show_the_chosen_method() {
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    auto o = make(engine, R"(
import QtQuick
import Sonora
Item {
    width: 1280; height: 720
    QtObject {
        id: fake
        property int method: 1
        property var methods: ["One", "Two"]
        property bool busy: false
        property real progress: 0
        property string caveat: ""
        property string status: ""
        property string notice: ""
        signal split(int tracks)
        function open() {}
    }
    StemSplitDialog { shell: null; controller: fake }
}
)");
    auto* root = qobject_cast<QQuickItem*>(o.get());
    CHECK(root != nullptr);
    QQuickItem* one = named(root, k("stemMethod0"));
    QQuickItem* two = named(root, k("stemMethod1"));
    CHECK(one != nullptr && two != nullptr);
    CHECK(!one->property("active").toBool() && two->property("active").toBool());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (a_tall_dialog_scrolls() != 0) return 1;
    if (the_track_list_reaches_every_track() != 0) return 1;
    if (preferences_fits_and_escape_closes_it() != 0) return 1;
    if (the_faceplate_scrolls_with_its_controls() != 0) return 1;
    if (stems_show_the_chosen_method() != 0) return 1;
    std::puts("PASS ui_dialog_fit");
    return 0;
}
