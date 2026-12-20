// SPDX-License-Identifier: GPL-3.0-or-later
#include "bass_mono_curve_item.h"

#include <QHoverEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

#include "bass_mono_curve.h"

namespace sonora::ui {
namespace {

constexpr double kMinHz = 20.0;
constexpr double kMaxHz = 20000.0;
constexpr double kMargin = 8.0;
constexpr int kPoints = 384;  // 128 per decade, 3 decades

double x_of(const QRectF& r, double hz) { return r.left() + r.width() * std::log10(hz / kMinHz) / 3.0; }
double hz_of(const QRectF& r, double x) { return kMinHz * std::pow(10.0, 3.0 * (x - r.left()) / r.width()); }
double y_of(const QRectF& r, double pct) {
    return r.bottom() - r.height() * std::clamp(pct, 0.0, kBassMonoMaxPct) / kBassMonoMaxPct;
}

QColor with_alpha(QColor c, double a) {
    c.setAlphaF(a);
    return c;
}

void label(QPainter& p, const QPointF& at, const QString& text, Qt::Alignment h = Qt::AlignHCenter) {
    const QRectF box(at.x() - 30, at.y(), 60, 12);
    p.drawText(box, h | Qt::AlignTop, text);
}

}  // namespace

BassMonoCurveItem::BassMonoCurveItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAcceptHoverEvents(true);
    setAntialiasing(true);
}

void BassMonoCurveItem::touch() {
    update();
    emit changed();
}

void BassMonoCurveItem::setFreqPosition(double v) { if (freq_ != v) { freq_ = v; touch(); } }
void BassMonoCurveItem::setSlopeStep(int v) { if (slope_ != v) { slope_ = v; touch(); } }
void BassMonoCurveItem::setLowPosition(double v) { if (low_ != v) { low_ = v; touch(); } }
void BassMonoCurveItem::setHighPosition(double v) { if (high_ != v) { high_ = v; touch(); } }
void BassMonoCurveItem::setBypassed(bool v) { if (bypassed_ != v) { bypassed_ = v; touch(); } }
void BassMonoCurveItem::setInk(const QColor& c) { if (ink_ != c) { ink_ = c; touch(); } }
void BassMonoCurveItem::setLineColor(const QColor& c) { if (line_ != c) { line_ = c; touch(); } }

QRectF BassMonoCurveItem::plot() const {
    return QRectF(kMargin + 14, kMargin + 4, width() - 2 * kMargin - 14, height() - 2 * kMargin - 8);
}

void BassMonoCurveItem::paint(QPainter* p) {
    const QRectF r = plot();
    if (r.width() < 40 || r.height() < 20) return;
    const BassMonoSettings s = bass_mono_from_positions(freq_, slope_, low_, high_);
    const BassMonoSettings shown = bypassed_ ? BassMonoSettings{s.mono_below_hz, s.slope_db, 100.0, 100.0} : s;
    const QColor line = bypassed_ ? with_alpha(ink_, 0.45) : line_;

    p->setRenderHint(QPainter::Antialiasing, true);
    p->fillRect(QRectF(0, 0, width(), height()), QColor(0x12, 0x16, 0x1a));
    QFont f = p->font();
    f.setPixelSize(9);
    p->setFont(f);

    // Grid: 20, 100, 1k, 10k, 20k and 0, 100, 200 %; 100 % is the "unchanged" reference.
    p->setPen(QPen(QColor(0x2b, 0x34, 0x3b), 1));
    for (double hz : {20.0, 100.0, 1000.0, 10000.0, 20000.0}) p->drawLine(QPointF(x_of(r, hz), r.top()), QPointF(x_of(r, hz), r.bottom()));
    for (double pct : {0.0, 200.0}) p->drawLine(QPointF(r.left(), y_of(r, pct)), QPointF(r.right(), y_of(r, pct)));
    p->setPen(QPen(with_alpha(ink_, 0.55), 1));
    p->drawLine(QPointF(r.left(), y_of(r, 100.0)), QPointF(r.right(), y_of(r, 100.0)));
    p->setPen(with_alpha(ink_, 0.7));
    const char* freq_names[] = {"20", "100", "1k", "10k", "20k"};
    const double freqs[] = {20.0, 100.0, 1000.0, 10000.0, 20000.0};
    for (int i = 0; i < 5; ++i) label(*p, QPointF(x_of(r, freqs[i]), r.bottom() + 2), freq_names[i]);
    for (double pct : {0.0, 100.0, 200.0})
        p->drawText(QRectF(2, y_of(r, pct) - 6, 20, 12), Qt::AlignRight | Qt::AlignVCenter, QString::number(static_cast<int>(pct)));

    // The transition band and the crossover, only while the crossover is in force.
    if (!bypassed_) {
        const double ratio = bass_mono_transition_ratio(s.slope_db);
        const double x0 = std::max(r.left(), x_of(r, s.mono_below_hz / ratio));
        const double x1 = std::min(r.right(), x_of(r, s.mono_below_hz * ratio));
        if (x1 > x0) p->fillRect(QRectF(x0, r.top(), x1 - x0, r.height()), with_alpha(line_, 0.18));
        const double xc = x_of(r, s.mono_below_hz);
        QPen dash(with_alpha(ink_, 0.6), 1, Qt::DashLine);
        p->setPen(dash);
        p->drawLine(QPointF(xc, r.top()), QPointF(xc, r.bottom()));
        // Beside the dashed line on a plate of the plot's own colour, never across it, and clear
        // of the 200 % gridline and the axis numbers: a number drawn over a line cannot be read.
        const QString hz_text = QString::fromStdString(bass_mono_hz_text(s.mono_below_hz));
        const double w = p->fontMetrics().horizontalAdvance(hz_text) + 8;
        const bool room_right = xc + 3 + w <= r.right();
        const QRectF plate(room_right ? xc + 3 : xc - 3 - w, r.top() + 3, w, 13);
        p->fillRect(plate, QColor(0x12, 0x16, 0x1a));
        p->setPen(line_);
        p->drawText(plate, Qt::AlignCenter, hz_text);
    }

    QPainterPath curve;
    for (int i = 0; i <= kPoints; ++i) {
        const double x = r.left() + r.width() * i / kPoints;
        const QPointF pt(x, y_of(r, bass_mono_side_percent(shown, hz_of(r, x))));
        if (i == 0) curve.moveTo(pt);
        else curve.lineTo(pt);
    }
    QPainterPath fill = curve;
    fill.lineTo(r.bottomRight());
    fill.lineTo(r.bottomLeft());
    fill.closeSubpath();
    p->fillPath(fill, with_alpha(line, 0.10));
    p->setPen(QPen(line, 2));
    p->drawPath(curve);
}

void BassMonoCurveItem::hoverMoveEvent(QHoverEvent* e) {
    const QRectF r = plot();
    const QPointF at = e->position();
    QString text;
    if (r.contains(at)) {
        const double hz = hz_of(r, at.x());
        const BassMonoSettings s = bass_mono_from_positions(freq_, slope_, low_, high_);
        const double pct = bypassed_ ? 100.0 : bass_mono_side_percent(s, hz);
        text = QString::fromStdString(bass_mono_hz_text(hz)) + QStringLiteral("  ") + QString::number(std::lround(pct)) +
               QStringLiteral(" %");
    }
    if (text != hover_text_) {
        hover_text_ = text;
        emit hoverChanged();
    }
}

void BassMonoCurveItem::hoverLeaveEvent(QHoverEvent*) {
    if (hover_text_.isEmpty()) return;
    hover_text_.clear();
    emit hoverChanged();
}

}  // namespace sonora::ui
