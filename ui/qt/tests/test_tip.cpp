// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tooltip bubble (Tip.qml) and the button that carries one (SButton.qml):
//   - shown at once by default, as the tests that force `shown` rely on;
//   - with a delay it stays hidden until the pointer has rested, and a
//     pointer that leaves first never shows it;
//   - under a parent at the window's right edge it stays inside the window
//     (a button at the edge of a side panel), and elsewhere it is centred;
//   - a button hands its tip and its delay to the bubble, and says when the
//     pointer is over it.
// The delayed case waits on the bubble becoming visible, bounded; no sleep.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cmath>
#include <cstdio>

#include "register_types.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

const char* kScene = R"(
import QtQuick
import Sonora
Item {
    width: 400; height: 200
    Item {
        objectName: "middle"
        x: 180; y: 20; width: 40; height: 20
        Tip { objectName: "plain"; text: "A tooltip of some length, for the test" }
    }
    Item {
        objectName: "edge"
        x: 356; y: 60; width: 40; height: 20
        Tip { objectName: "atEdge"; text: "A tooltip of some length, for the test" }
    }
    Item {
        x: 20; y: 100; width: 40; height: 20
        Tip { objectName: "slow"; text: "After a rest"; delay: 40 }
    }
    Item {
        x: 180; y: 120; width: 40; height: 20
        Tip { objectName: "floating"; text: "Above its siblings"; floating: true }
    }
    Rectangle { objectName: "later"; y: 80; width: 400; height: 40 }
    SButton {
        objectName: "button"
        x: 20; y: 150
        text: "S"
        tip: "Solo"
        tipDelay: 700
    }
}
)";

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

// The first child of `item` that has a `delay`: its tooltip.
QQuickItem* tip_of(QQuickItem* item) {
    for (QQuickItem* c : item->childItems())
        if (c->property("delay").isValid() && c->property("shown").isValid()) return c;
    return nullptr;
}

int run() {
    QQuickView view;
    QQmlComponent component(view.engine());
    component.setData(kScene, QUrl(QStringLiteral("qrc:/sonora/qml/TipTest.qml")));
    for (const auto& e : component.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    QQuickItem* root = qobject_cast<QQuickItem*>(component.create());
    CHECK(root != nullptr);
    view.setContent(QUrl(), &component, root);
    view.resize(400, 200);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));

    // At once, and centred under its parent.
    QQuickItem* plain = named(root, QStringLiteral("plain"));
    CHECK(plain != nullptr && !plain->isVisible());
    plain->setProperty("shown", true);
    CHECK(plain->isVisible());
    const QRectF mid = plain->mapRectToItem(root, QRectF(0, 0, plain->width(), plain->height()));
    CHECK(std::fabs(mid.center().x() - 200.0) < 1.0);

    // At the window's right edge it stays inside the window.
    QQuickItem* at_edge = named(root, QStringLiteral("atEdge"));
    at_edge->setProperty("shown", true);
    const QRectF e = at_edge->mapRectToItem(root, QRectF(0, 0, at_edge->width(), at_edge->height()));
    CHECK(at_edge->isVisible() && e.right() <= 400.0 - 1.0 && e.width() > 60);
    // Centred, it would have run past the edge: the clamp did something.
    CHECK(376.0 + e.width() / 2 > 400.0);

    // Delayed: hidden when asked, visible once the pointer has rested.
    QQuickItem* slow = named(root, QStringLiteral("slow"));
    slow->setProperty("shown", true);
    CHECK(!slow->isVisible());
    CHECK(QTest::qWaitFor([&]() { return slow->isVisible(); }, 5000));
    // Leaving hides it at once and starts the rest again.
    slow->setProperty("shown", false);
    CHECK(!slow->isVisible() && !slow->property("rested").toBool());
    slow->setProperty("shown", true);
    CHECK(!slow->isVisible());
    slow->setProperty("shown", false);

    // A floating bubble leaves its control's subtree, so a later sibling
    // cannot paint over it, and goes home when it hides.
    QQuickItem* floating = named(root, QStringLiteral("floating"));
    CHECK(floating != nullptr);
    QQuickItem* home = floating->parentItem();
    floating->setProperty("shown", true);
    CHECK(floating->isVisible() && floating->parentItem() == view.contentItem());
    const QRectF f = floating->mapRectToScene(QRectF(0, 0, floating->width(), floating->height()));
    CHECK(std::fabs(f.center().x() - 200.0) < 1.0 && f.bottom() <= 120.0);
    floating->setProperty("shown", false);
    CHECK(floating->parentItem() == home && !floating->isVisible());

    // A primary button is filled with the brand green.
    QQuickItem* primary = named(root, QStringLiteral("button"));
    primary->setProperty("primary", true);
    CHECK(primary->property("color").value<QColor>() == QColor::fromRgb(0x5a, 0xd1, 0xa0));
    primary->setProperty("primary", false);

    // The button hands its tip and its delay on, and reports the pointer.
    QQuickItem* button = named(root, QStringLiteral("button"));
    QQuickItem* tip = tip_of(button);
    CHECK(button != nullptr && tip != nullptr);
    CHECK(tip->property("text").toString() == QStringLiteral("Solo") && tip->property("delay").toInt() == 700);
    CHECK(!button->property("hovered").toBool());
    const QPoint over = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
    QTest::mouseMove(&view, over + QPoint(1, 0));
    QTest::mouseMove(&view, over);
    QCoreApplication::processEvents();
    CHECK(button->property("hovered").toBool());
    // Over it, but not yet rested: no bubble.
    CHECK(tip->property("shown").toBool() && !tip->isVisible());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (run()) return 1;
    std::printf("tip: ok\n");
    return 0;
}
