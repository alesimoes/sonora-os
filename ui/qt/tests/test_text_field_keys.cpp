// SPDX-License-Identifier: GPL-3.0-or-later
//
// A text field owns the keys while it has the focus, without having to say
// so: the mixer's bus name did not call ShellModel::setTextEntry, so typing
// a name ran the profile's commands (Space played) and the field stayed
// empty. A read-only field and an unfocused window still give the keys to
// the profile.
#include <QQmlComponent>
#include <QQmlEngine>

#include "menu_fixture.h"

using namespace menu_test;

namespace {

const char* const kScene = R"(
import QtQuick
Item {
    width: 400; height: 200
    TextInput { objectName: "plain"; width: 200; height: 20 }
    TextEdit { objectName: "area"; y: 40; width: 200; height: 40 }
    TextInput { objectName: "shown"; y: 100; width: 200; height: 20; readOnly: true; text: "fixed" }
    Item { objectName: "other"; y: 140; width: 10; height: 10; focus: false }
}
)";

int played(const test::RecordingAdapter& e) {
    int n = 0;
    for (const auto& s : e.sent)
        if (s.command == "transport.toggle_play") ++n;
    return n;
}

// QTest::keyClicks takes only a QWidget.
void type(QQuickView& view, const QString& text) {
    for (const QChar c : text) QTest::keyClick(&view, c.toLatin1());
}

int run() {
    Window w;
    QQmlComponent component(w.view.engine());
    component.setData(kScene, QUrl(QStringLiteral("qrc:/sonora/qml/TextFieldKeysTest.qml")));
    for (const auto& e : component.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    auto* root = qobject_cast<QQuickItem*>(component.create());
    CHECK(root != nullptr);
    w.view.setContent(QUrl(), &component, root);
    w.model.routeKeysFrom(&w.view);
    w.view.show();
    CHECK(QTest::qWaitForWindowExposed(&w.view));
    CHECK(!w.model.textEntry());

    // Nothing focused: Space is the profile's.
    QTest::keyClick(&w.view, Qt::Key_Space);
    CHECK(played(w.engine) == 1);

    // In a field that never called setTextEntry: the letters, digits and
    // Space are text, and no command runs.
    QQuickItem* plain = named(root, QStringLiteral("plain"));
    CHECK(plain != nullptr);
    plain->forceActiveFocus();
    type(w.view, QStringLiteral("Bus 1"));
    CHECK(plain->property("text").toString() == QStringLiteral("Bus 1"));
    CHECK(played(w.engine) == 1);

    QQuickItem* area = named(root, QStringLiteral("area"));
    CHECK(area != nullptr);
    area->forceActiveFocus();
    type(w.view, QStringLiteral("a r"));
    CHECK(area->property("text").toString() == QStringLiteral("a r"));
    CHECK(played(w.engine) == 1);

    // Read-only: it only shows text, so Space plays again.
    QQuickItem* shown = named(root, QStringLiteral("shown"));
    CHECK(shown != nullptr);
    shown->forceActiveFocus();
    QTest::keyClick(&w.view, Qt::Key_Space);
    CHECK(played(w.engine) == 2);
    CHECK(shown->property("text").toString() == QStringLiteral("fixed"));

    // A field hidden while it had the focus no longer takes the keys.
    plain->forceActiveFocus();
    plain->setVisible(false);
    QTest::keyClick(&w.view, Qt::Key_Space);
    CHECK(played(w.engine) == 3);
    CHECK(plain->property("text").toString() == QStringLiteral("Bus 1"));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    const int r = run();
    if (r != 0) std::fprintf(stderr, "ui text_field_keys: failed\n");
    return r;
}
