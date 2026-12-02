// SPDX-License-Identifier: GPL-3.0-or-later
#include "goniometer_item.h"

#include <QMetaObject>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGRendererInterface>
#include <QSGVertexColorMaterial>
#include <algorithm>
#include <cmath>

namespace sonora::ui {

namespace {

// QSGVertexColorMaterial reads premultiplied colour.
void set_vertex(QSGGeometry::ColoredPoint2D& v, float x, float y, const QColor& c, float intensity) {
    const float a = std::clamp(intensity, 0.0f, 1.0f);
    v.set(x, y, static_cast<uchar>(c.red() * a), static_cast<uchar>(c.green() * a),
          static_cast<uchar>(c.blue() * a), static_cast<uchar>(255.0f * a));
}

}  // namespace

GoniometerItem::GoniometerItem(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents, true);
}

void GoniometerItem::setSource(QObject* s) {
    if (source_ == s) return;
    source_ = s;
    emit sourceChanged();
}

void GoniometerItem::setColor(const QColor& c) {
    if (color_ == c) return;
    color_ = c;
    emit colorChanged();
    update();
}

void GoniometerItem::setDotSize(qreal px) {
    if (qFuzzyCompare(dot_size_, px)) return;
    dot_size_ = px;
    emit dotSizeChanged();
    update();
}

void GoniometerItem::setLive(bool on) {
    if (live_ == on) return;
    live_ = on;
    emit liveChanged();
    update();
}

void GoniometerItem::setPoints(const QVector<float>& xyi) {
    const int before = pointCount();
    points_ = xyi;
    if (pointCount() != before) emit pointCountChanged();
    update();
}

void GoniometerItem::refresh() {
    QVector<float> fresh;
    if (live_ && source_ != nullptr) {
        // A source without copyPoints draws nothing: no points is the honest
        // picture of "nothing to show".
        QMetaObject::invokeMethod(source_, "copyPoints", Qt::DirectConnection,
                                  Q_RETURN_ARG(QVector<float>, fresh));
    }
    setPoints(fresh);
}

int GoniometerItem::fill_dots(const float* xyi, int n, float w, float h, float dot,
                              const QColor& color, QSGGeometry::ColoredPoint2D* vertices,
                              quint16* indices) {
    const int count = std::max(0, std::min(n, kMaxPoints));
    const float half = std::min(w, h) / 2.0f;
    const float cx = w / 2.0f;
    const float cy = h / 2.0f;
    const float r = dot / 2.0f;
    for (int i = 0; i < count; ++i) {
        const float x = std::clamp(xyi[3 * i], -1.0f, 1.0f);
        const float y = std::clamp(xyi[3 * i + 1], -1.0f, 1.0f);
        const float intensity = xyi[3 * i + 2];
        const float px = cx + x * half;
        const float py = cy - y * half;
        QSGGeometry::ColoredPoint2D* v = vertices + i * kVerticesPerDot;
        set_vertex(v[0], px - r, py - r, color, intensity);
        set_vertex(v[1], px + r, py - r, color, intensity);
        set_vertex(v[2], px + r, py + r, color, intensity);
        set_vertex(v[3], px - r, py + r, color, intensity);
        quint16* ix = indices + i * kIndicesPerDot;
        const quint16 base = static_cast<quint16>(i * kVerticesPerDot);
        ix[0] = base;
        ix[1] = static_cast<quint16>(base + 1);
        ix[2] = static_cast<quint16>(base + 2);
        ix[3] = base;
        ix[4] = static_cast<quint16>(base + 2);
        ix[5] = static_cast<quint16>(base + 3);
    }
    return count;
}

QSGNode* GoniometerItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    // The software adaptation cannot draw a custom geometry node; the shell
    // already says, in red, that meters are unavailable on that path.
    if (window() && window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        delete old;
        return nullptr;
    }
    auto* node = static_cast<QSGGeometryNode*>(old);
    if (node == nullptr) {
        node = new QSGGeometryNode;
        auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0, 0);
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(geometry);
        node->setFlag(QSGNode::OwnsGeometry);
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlag(QSGNode::OwnsMaterial);
    }
    const int n = live_ ? std::min(pointCount(), kMaxPoints) : 0;
    QSGGeometry* geometry = node->geometry();
    // Reallocates only when the number of dots changes.
    if (geometry->vertexCount() != n * kVerticesPerDot) {
        geometry->allocate(n * kVerticesPerDot, n * kIndicesPerDot);
    }
    if (n > 0) {
        fill_dots(points_.constData(), n, static_cast<float>(width()), static_cast<float>(height()),
                  static_cast<float>(dot_size_), color_, geometry->vertexDataAsColoredPoint2D(),
                  geometry->indexDataAsUShort());
    }
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}

}  // namespace sonora::ui
