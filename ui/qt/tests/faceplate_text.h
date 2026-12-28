// SPDX-License-Identifier: GPL-3.0-or-later
//
// The no-overlap rule of the console faceplates (docs/design/console-channel,
// section 7a): no visible text of a panel may touch another, cross a knob or a
// button it does not belong to, or leave its panel. Ink rectangles from
// QFontMetricsF, mapped to the window.
#pragma once

#include <QFont>
#include <QFontMetricsF>
#include <QQuickItem>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace sonora::ui::test {

struct Ink {
    QQuickItem* item;
    QString text;
    QRectF box;
};

inline void collect_text(QQuickItem* item, QQuickItem* root, std::vector<Ink>& texts,
                         std::vector<QQuickItem*>& knobs, std::vector<QQuickItem*>& buttons) {
    if (!item->isVisible() || item->opacity() <= 0.0) return;
    const QString name = item->objectName();
    if ((name.startsWith(QStringLiteral("face_")) && item->property("size").isValid()) ||
        name.startsWith(QStringLiteral("faceDualRing_")))
        knobs.push_back(item);
    if (name.startsWith(QStringLiteral("faceButton_"))) buttons.push_back(item);
    const QString text = item->property("text").toString();
    if (!text.isEmpty() && item->property("baselineOffset").isValid() && item->property("font").isValid() &&
        item->property("paintedWidth").isValid()) {
        const QFontMetricsF fm(item->property("font").value<QFont>());
        const QRectF tight = fm.tightBoundingRect(text);
        const double painted = item->property("paintedWidth").toDouble();
        const double left = (item->width() - painted) / 2.0;
        const QRectF local(left + tight.x(), item->baselineOffset() + tight.y(), tight.width(), tight.height());
        texts.push_back({item, text, item->mapRectToItem(root, local)});
    }
    for (QQuickItem* c : item->childItems()) collect_text(c, root, texts, knobs, buttons);
}

inline bool is_within(QQuickItem* item, const QQuickItem* ancestor) {
    for (QQuickItem* p = item; p != nullptr; p = p->parentItem())
        if (p == ancestor) return true;
    return false;
}

// Prints every finding; true when there are none. `scale` is the panel's draw
// scale, so the 1 px gap is a design pixel.
inline bool text_is_clear(QQuickItem* root, QQuickItem* panel, double scale) {
    std::vector<Ink> texts;
    std::vector<QQuickItem*> knobs, buttons;
    collect_text(panel, root, texts, knobs, buttons);
    const double gap = 0.5 * scale;
    bool clear = !texts.empty();
    const QRectF bounds = panel->mapRectToItem(root, QRectF(0, 0, panel->width(), panel->height()));
    auto fail = [&clear](const char* what, const QString& a, const QString& b) {
        std::fprintf(stderr, "text layout: %s: \"%s\" / \"%s\"\n", what, qPrintable(a), qPrintable(b));
        clear = false;
    };
    for (std::size_t i = 0; i < texts.size(); ++i) {
        const Ink& t = texts[i];
        if (!bounds.contains(t.box)) fail("leaves the panel", t.text, panel->objectName());
        for (std::size_t j = i + 1; j < texts.size(); ++j)
            if (t.box.adjusted(-gap, -gap, gap, gap).intersects(texts[j].box)) fail("overlaps", t.text, texts[j].text);
        for (QQuickItem* k : knobs) {
            const QRectF r = k->mapRectToItem(root, QRectF(0, 0, k->width(), k->height()));
            const QPointF c = r.center();
            const double dx = std::max({t.box.left() - c.x(), 0.0, c.x() - t.box.right()});
            const double dy = std::max({t.box.top() - c.y(), 0.0, c.y() - t.box.bottom()});
            if (std::hypot(dx, dy) < r.width() / 2.0) fail("crosses a knob", t.text, k->objectName());
        }
        for (QQuickItem* b : buttons) {
            const QRectF r = b->mapRectToItem(root, QRectF(0, 0, b->width(), b->height()));
            if (!is_within(t.item, b) && r.intersects(t.box)) fail("crosses a button", t.text, b->objectName());
        }
    }
    return clear;
}

}  // namespace sonora::ui::test
