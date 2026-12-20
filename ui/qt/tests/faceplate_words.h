// SPDX-License-Identifier: GPL-3.0-or-later
//
// "No two printed words of a faceplate overlap": every visible Text under a
// panel, as the ink it covers (its content, placed by its alignment inside
// the width it was given), compared in pairs. Words turned along a radius
// (a dial's) are skipped: their boxes are the rotated rectangle's.
#pragma once

#include <QQuickItem>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "clarity_rig.h"

namespace sonora::ui::test {

struct Words {
    std::vector<QRectF> boxes;
    std::vector<QString> names;
};

inline void collect_words(QQuickItem* root, QQuickItem* item, Words& out) {
    if (!item->isVisible() || item->opacity() <= 0.0) return;
    if (std::strcmp(item->metaObject()->className(), "QQuickText") == 0 && !item->property("text").toString().isEmpty() &&
        item->rotation() == 0.0) {
        bool turned = false;
        for (QQuickItem* up = item->parentItem(); up != nullptr && up != root; up = up->parentItem())
            if (up->rotation() != 0.0 && up->metaObject()->className() != std::string("QQuickRectangle")) turned = true;
        if (!turned) {
            const double cw = item->property("contentWidth").toDouble(), ch = item->property("contentHeight").toDouble();
            const int align = item->property("horizontalAlignment").toInt();
            const double dx = align == Qt::AlignHCenter ? (item->width() - cw) / 2 : align == Qt::AlignRight ? item->width() - cw : 0;
            const QRectF at = rect_in(root, item);
            const double s = at.width() / std::max(1.0, item->width());
            out.boxes.push_back(QRectF(at.left() + dx * s, at.top(), cw * s, ch * s));
            out.names.push_back(item->property("text").toString());
        }
    }
    for (QQuickItem* child : item->childItems()) collect_words(root, child, out);
}

// Prints every overlapping pair; returns how many.
inline int overlapping_words(QQuickItem* root, QQuickItem* panel, const char* what) {
    Words w;
    collect_words(root, panel, w);
    int bad = 0;
    for (size_t a = 0; a < w.boxes.size(); ++a)
        for (size_t b = a + 1; b < w.boxes.size(); ++b) {
            const QRectF in = w.boxes[a].intersected(w.boxes[b]);
            if (in.width() > 0.5 && in.height() > 0.5) {
                std::fprintf(stderr, "%s: words overlap: '%s' and '%s'\n", what, w.names[a].toUtf8().constData(),
                             w.names[b].toUtf8().constData());
                ++bad;
            }
        }
    return bad;
}

}  // namespace sonora::ui::test
