// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sonora Loudness goniometer's dots (ADR-0354), drawn in the Qt Quick scene
// graph like MeterItem (ADR-0006): one fixed vertex buffer of small quads in
// one vertex-colour material, rewritten each frame. Nothing is a QML object
// per point.
//
// The item draws what a source gives it and computes nothing about audio: the
// source (goniometer_geometry through the monitor model) owns the
// rotation, the auto-scale and the persistence. It must answer
//     Q_INVOKABLE QVector<float> copyPoints() const
// with flat triples (x, y, intensity): x and y in -1..1 on the plot (y up),
// intensity 0..1 (the persistence: a dot that is fading is dim). At most
// kMaxPoints are drawn; the rest are ignored, never an error.
//
// The points are fetched in refresh() on the GUI thread and read by the render
// thread while the GUI thread waits in the scene graph's sync step, so the
// source needs no lock for this item.
#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include <QSGGeometry>
#include <QVector>

class QSGNode;

namespace sonora::ui {

class GoniometerItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QObject* source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    // Side of each dot in pixels.
    Q_PROPERTY(qreal dotSize READ dotSize WRITE setDotSize NOTIFY dotSizeChanged)
    // False draws nothing: an engine that is gone leaves an empty scope, not
    // the last picture.
    Q_PROPERTY(bool live READ live WRITE setLive NOTIFY liveChanged)
    Q_PROPERTY(int pointCount READ pointCount NOTIFY pointCountChanged)

public:
    static constexpr int kMaxPoints = 2048;
    static constexpr int kVerticesPerDot = 4;
    static constexpr int kIndicesPerDot = 6;

    explicit GoniometerItem(QQuickItem* parent = nullptr);

    QObject* source() const { return source_; }
    void setSource(QObject* s);
    QColor color() const { return color_; }
    void setColor(const QColor& c);
    qreal dotSize() const { return dot_size_; }
    void setDotSize(qreal px);
    bool live() const { return live_; }
    void setLive(bool on);
    int pointCount() const { return static_cast<int>(points_.size() / 3); }

    // One frame: fetches the source's points and schedules the redraw. The
    // owner calls it from its frame animation.
    Q_INVOKABLE void refresh();
    // The points by hand (tests, a source that is not a QObject).
    void setPoints(const QVector<float>& xyi);

    // Pure: the quads of `n` points (flat x, y, intensity) on a square plot
    // as large as fits, centred in a `w` by `h` item. Fills 4 vertices and 6
    // indices per point and returns the number of points written (n clamped
    // to kMaxPoints).
    static int fill_dots(const float* xyi, int n, float w, float h, float dot, const QColor& color,
                         QSGGeometry::ColoredPoint2D* vertices, quint16* indices);

signals:
    void sourceChanged();
    void colorChanged();
    void dotSizeChanged();
    void liveChanged();
    void pointCountChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;

private:
    QPointer<QObject> source_;
    QColor color_{QStringLiteral("#7fe08a")};
    qreal dot_size_ = 2.5;
    bool live_ = true;
    QVector<float> points_;
};

}  // namespace sonora::ui
