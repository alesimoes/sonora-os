// SPDX-License-Identifier: GPL-3.0-or-later
//
// The numbers printed on the faceplates' VU dial (FaceVu.qml), measured with
// the bundled font at every size a faceplate gives the meter: each digit
// string lies inside the dial, no two touch, and the needle's tip stops short
// of all of them.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRectF>
#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

#include "register_types.h"
#include "test_font_helper.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

double distance_to(const QRectF& r, double x, double y) {
    const double dx = std::max({r.left() - x, 0.0, x - r.right()});
    const double dy = std::max({r.top() - y, 0.0, y - r.bottom()});
    return std::hypot(dx, dy);
}

// Repeater delegates hang under the dial as visual items, not as QObject children.
void collect(QQuickItem* item, const QString& name, QList<QQuickItem*>& out) {
    for (QQuickItem* c : item->childItems()) {
        if (c->objectName() == name) out.append(c);
        collect(c, name, out);
    }
}

int at_size(QQmlEngine& engine, int w, int h) {
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/FaceVu.qml")));
    QVariantMap props{{"width", w}, {"height", h}, {"valid", true}, {"value", 0.0}};
    QObject* o = comp.createWithInitialProperties(props);
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    auto* root = qobject_cast<QQuickItem*>(o);
    QQuickItem* dial = root->findChild<QQuickItem*>(QStringLiteral("faceVuDial"));
    QQuickItem* needle = root->findChild<QQuickItem*>(QStringLiteral("faceVuNeedle"));
    CHECK(dial != nullptr && needle != nullptr);
    QList<QQuickItem*> numbers;
    collect(dial, QStringLiteral("faceVuNumber"), numbers);
    CHECK(numbers.size() == 9);
    const QRectF inside(0, 0, dial->width(), dial->height());
    const double px = dial->property("px").toDouble();
    const double py = dial->property("py").toDouble();
    std::vector<QRectF> boxes;
    for (QQuickItem* n : numbers) {
        const QRectF r = n->mapRectToItem(dial, QRectF(0, 0, n->width(), n->height()));
        std::fprintf(stderr, "  %dx%d %s: %.1f..%.1f of %.1f\n", w, h, qPrintable(n->property("text").toString()),
                     r.left(), r.right(), dial->width());
        CHECK(r.width() > 0 && n->property("font").value<QFont>().pixelSize() >= 9);
        CHECK(inside.contains(r));
        // The needle's tip is its length from the pivot, whichever way it points.
        CHECK(distance_to(r, px, py) > needle->height());
        boxes.push_back(r);
    }
    for (size_t i = 0; i < boxes.size(); ++i)
        for (size_t j = i + 1; j < boxes.size(); ++j) CHECK(!boxes[i].intersects(boxes[j]));
    delete o;
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (!sonora_test::registerTestFont()) return 1;
    sonora::ui::register_types();
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    for (const auto& s : {std::pair<int, int>{192, 107}, {180, 96}, {176, 100}, {170, 95}, {230, 124}})
        if (at_size(engine, s.first, s.second)) return 1;
    std::printf("face_vu_geometry: ok\n");
    return 0;
}
