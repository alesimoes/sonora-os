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
constexpr double kDecades = 2.0;  // to 2 kHz
constexpr double kMargin = 8.0;
constexpr int kPoints = 256;  // 128 per decade

double x_of(const QRectF& r, double hz) { return r.left() + r.width() * std::log10(hz / kMinHz) / kDecades; }
double hz_of(const QRectF& r, double x) { return kMinHz * std::pow(10.0, kDecades * (x - r.left()) / r.width()); }
double y_of(const QRectF& r, double db) {
    const double at = (std::clamp(db, kBassMonoFloorDb, kBassMonoTopDb) - kBassMonoFloorDb) / (kBassMonoTopDb - kBassMonoFloorDb);
    return r.bottom() - r.height() * at;
}
double y_of_phase(const QRectF& r, double degrees) { return r.bottom() - r.height() * std::fabs(degrees) / 180.0; }

const QColor kPhase(0x7f, 0xb8, 0xd8);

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
void BassMonoCurveItem::setCleanOnDial(bool v) { if (clean_on_dial_ != v) { clean_on_dial_ = v; touch(); } }
void BassMonoCurveItem::setBypassed(bool v) { if (bypassed_ != v) { bypassed_ = v; touch(); } }
void BassMonoCurveItem::setInk(const QColor& c) { if (ink_ != c) { ink_ = c; touch(); } }
void BassMonoCurveItem::setLineColor(const QColor& c) { if (line_ != c) { line_ = c; touch(); } }

QRectF BassMonoCurveItem::plot() const {
    return QRectF(kMargin + 14, kMargin, width() - 2 * kMargin - 32, height() - 2 * kMargin - 6);
}

void BassMonoCurveItem::paint(QPainter* p) {
    const QRectF r = plot();
    if (r.width() < 40 || r.height() < 20) return;
    const BassMonoSettings s = bass_mono_from_positions(freq_, slope_, low_, high_, clean_on_dial_);
    const BassMonoSettings shown = bypassed_ ? BassMonoSettings{s.mono_below_hz, s.slope_db, 100.0, 100.0} : s;
    const QColor line = bypassed_ ? with_alpha(ink_, 0.45) : line_;

    p->setRenderHint(QPainter::Antialiasing, true);
    p->fillRect(QRectF(0, 0, width(), height()), QColor(0x12, 0x16, 0x1a));
    QFont f = p->font();
    f.setPixelSize(9);
    p->setFont(f);

    // Grid: 0 dB (unchanged) is the bright line. Phase in degrees on the right.
    p->setPen(QPen(QColor(0x2b, 0x34, 0x3b), 1));
    for (double hz : {20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0})
        p->drawLine(QPointF(x_of(r, hz), r.top()), QPointF(x_of(r, hz), r.bottom()));
    for (double db : {6.0, -12.0, -24.0, -36.0}) p->drawLine(QPointF(r.left(), y_of(r, db)), QPointF(r.right(), y_of(r, db)));
    p->setPen(QPen(with_alpha(ink_, 0.55), 1));
    p->drawLine(QPointF(r.left(), y_of(r, 0.0)), QPointF(r.right(), y_of(r, 0.0)));
    p->setPen(with_alpha(ink_, 0.7));
    const char* freq_names[] = {"20", "50", "100", "200", "500", "1k", "2k"};
    const double freqs[] = {20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0};
    for (int i = 0; i < 7; ++i) label(*p, QPointF(x_of(r, freqs[i]), r.bottom() + 2), freq_names[i]);
    for (double db : {6.0, 0.0, -12.0, -24.0, -36.0})
        p->drawText(QRectF(0, y_of(r, db) - 6, 20, 12), Qt::AlignRight | Qt::AlignVCenter, QString::number(static_cast<int>(db)));
    p->setPen(with_alpha(kPhase, 0.9));
    for (double deg : {0.0, 90.0, 180.0})
        p->drawText(QRectF(r.right() + 2, y_of_phase(r, deg) - 6, 24, 12), Qt::AlignLeft | Qt::AlignVCenter,
                    QString::number(static_cast<int>(deg)) + QStringLiteral("\u00b0"));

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
        // of the +6 dB gridline and the axis numbers: a number drawn over a line cannot be read.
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
        const QPointF pt(x, y_of(r, bass_mono_side_db(shown, hz_of(r, x))));
        if (i == 0) curve.moveTo(pt);
        else curve.lineTo(pt);
    }
    QPainterPath fill = curve;
    fill.lineTo(r.bottomRight());
    fill.lineTo(r.bottomLeft());
    fill.closeSubpath();
    p->fillPath(fill, with_alpha(line, 0.10));
    if (!bypassed_) {
        QPainterPath phase;
        for (int i = 0; i <= kPoints; ++i) {
            const double x = r.left() + r.width() * i / kPoints;
            const QPointF pt(x, y_of_phase(r, bass_mono_side_degrees(shown, hz_of(r, x))));
            if (i == 0) phase.moveTo(pt);
            else phase.lineTo(pt);
        }
        p->setPen(QPen(with_alpha(kPhase, 0.8), 1, Qt::DotLine));
        p->drawPath(phase);
    }
    p->setPen(QPen(line, 2));
    p->drawPath(curve);
    // The point 6 dB down: what the ear takes for where the fold starts.
    const double fold = bypassed_ ? 0.0 : bass_mono_fold_hz(s);
    if (fold >= kMinHz && fold <= 2000.0) {
        p->setPen(QPen(ink_, 1));
        p->setBrush(line_);
        p->drawEllipse(QPointF(x_of(r, fold), y_of(r, bass_mono_side_db(s, fold))), 3.5, 3.5);
    }
}

QString BassMonoCurveItem::foldText() const {
    if (bypassed_) return QStringLiteral("bypassed: sides unchanged");
    const double fold = bass_mono_fold_hz(bass_mono_from_positions(freq_, slope_, low_, high_, clean_on_dial_));
    if (!(fold > 0.0)) return QStringLiteral("sides never 6 dB down");
    return QStringLiteral("sides 6 dB down at ") + QString::fromStdString(bass_mono_hz_text(fold));
}

void BassMonoCurveItem::hoverMoveEvent(QHoverEvent* e) {
    const QRectF r = plot();
    const QPointF at = e->position();
    QString text;
    if (r.contains(at)) {
        const double hz = hz_of(r, at.x());
        const BassMonoSettings s = bass_mono_from_positions(freq_, slope_, low_, high_, clean_on_dial_);
        const BassMonoSettings now = bypassed_ ? BassMonoSettings{s.mono_below_hz, s.slope_db, 100.0, 100.0, true} : s;
        const double degrees = bypassed_ ? 0.0 : bass_mono_side_degrees(now, hz);
        text = QStringLiteral("%1  %2 dB  %3 %  %4\u00b0")
                   .arg(QString::fromStdString(bass_mono_hz_text(hz)))
                   .arg(bypassed_ ? 0.0 : bass_mono_side_db(now, hz), 0, 'f', 1)
                   .arg(bypassed_ ? 100 : static_cast<int>(std::lround(bass_mono_side_percent(now, hz))))
                   .arg(static_cast<int>(std::lround(degrees)));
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
