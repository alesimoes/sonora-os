// SPDX-License-Identifier: GPL-3.0-or-later
#include "stereo_lock_meter_item.h"

#include <QPainter>
#include <QPolygonF>
#include <cmath>
#include <limits>

#include "stereo_lock_layout.h"

namespace sonora::ui {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kBarWidth = 160.0;
constexpr double kBarHeight = 12.0;
constexpr double kBarLeft = 8.0;
// Rows of the item (its height is 100): label and readout, trough, scale.
constexpr double kBalanceRow = 0.0;
constexpr double kCorrRow = 48.0;

const QColor kTrough(0x10, 0x16, 0x1a);
const QColor kGrid(0x27, 0x32, 0x3a);
const QColor kPointer(0x3f, 0xd0, 0xc4);
const QColor kTarget(0xff, 0xd3, 0x6b);
const QColor kDim(0xb3, 0xab, 0x92);

QString q(const std::string& s) { return QString::fromStdString(s); }

bool same(double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; }

void set_if(double& field, double v, bool& moved) {
    if (same(field, v)) return;
    field = v;
    moved = true;
}

}  // namespace

StereoLockMeterItem::StereoLockMeterItem(QQuickItem* parent)
    : QQuickPaintedItem(parent),
      bal_in_(kNaN), bal_out_(kNaN), corr_in_(kNaN), corr_out_(kNaN),
      shown_bal_in_(kNaN), shown_bal_out_(kNaN), shown_corr_in_(kNaN), shown_corr_out_(kNaN) {
    setAntialiasing(true);
    setImplicitWidth(176);
    setImplicitHeight(100);
}

void StereoLockMeterItem::touch() {
    update();
    emit changed();
}

#define SONORA_SL_SETTER(Name, field, shown)                       \
    void StereoLockMeterItem::Name(double v) {                     \
        if (!stereo_lock_has_reading(v)) v = kNaN; /* sentinel */  \
        if (same(field, v)) return;                                \
        field = v;                                                 \
        /* a reading that goes away is hidden at once */           \
        if (!stereo_lock_has_reading(v)) shown = v;                \
        touch();                                                   \
    }
SONORA_SL_SETTER(setBalanceIn, bal_in_, shown_bal_in_)
SONORA_SL_SETTER(setBalanceOut, bal_out_, shown_bal_out_)
SONORA_SL_SETTER(setCorrIn, corr_in_, shown_corr_in_)
SONORA_SL_SETTER(setCorrOut, corr_out_, shown_corr_out_)
#undef SONORA_SL_SETTER

void StereoLockMeterItem::setTarget(double v) { if (target_ != v) { target_ = v; touch(); } }
void StereoLockMeterItem::setBypassed(bool v) { if (bypassed_ != v) { bypassed_ = v; touch(); } }
void StereoLockMeterItem::setBalanceActive(bool v) { if (bal_active_ != v) { bal_active_ = v; touch(); } }
void StereoLockMeterItem::setCorrActive(bool v) { if (corr_active_ != v) { corr_active_ = v; touch(); } }
void StereoLockMeterItem::setInk(const QColor& c) { if (ink_ != c) { ink_ = c; touch(); } }

bool StereoLockMeterItem::balance_out_shown() const { return !bypassed_ && bal_active_; }
bool StereoLockMeterItem::corr_out_shown() const { return !bypassed_ && corr_active_; }

QString StereoLockMeterItem::balanceText() const { return q(stereo_lock_balance_text(bal_in_, bal_out_, balance_out_shown())); }
QString StereoLockMeterItem::corrText() const { return q(stereo_lock_corr_text(corr_in_, corr_out_, corr_out_shown())); }

void StereoLockMeterItem::advance(double ms) {
    bool moved = false;
    set_if(shown_bal_in_, stereo_lock_smooth(shown_bal_in_, bal_in_, ms), moved);
    set_if(shown_bal_out_, stereo_lock_smooth(shown_bal_out_, bal_out_, ms), moved);
    set_if(shown_corr_in_, stereo_lock_smooth(shown_corr_in_, corr_in_, ms), moved);
    set_if(shown_corr_out_, stereo_lock_smooth(shown_corr_out_, corr_out_, ms), moved);
    if (moved) touch();
}

void StereoLockMeterItem::paint(QPainter* p) {
    p->setRenderHint(QPainter::Antialiasing, true);
    QFont f = p->font();
    // 11 px in a drawing shown at 3/4: 8 px on the panel, the least that reads.
    f.setPixelSize(11);
    p->setFont(f);
    const QColor legend = ink_;
    const QColor cursor = bypassed_ ? kDim : ink_;

    struct Row {
        double top;
        const char* label;
        QString text;
        double in, out;  // fractions -1..1, NaN: not drawn
        bool out_shown;
    };
    const Row rows[2] = {
        {kBalanceRow, "L-R  dB", balanceText(), stereo_lock_balance_fraction(shown_bal_in_),
         stereo_lock_balance_fraction(shown_bal_out_), balance_out_shown()},
        {kCorrRow, "CORR", corrText(), stereo_lock_corr_fraction(shown_corr_in_),
         stereo_lock_corr_fraction(shown_corr_out_), corr_out_shown()},
    };
    for (const Row& r : rows) {
        const double trough_y = r.top + 14;
        const double mid = kBarLeft + kBarWidth / 2;
        const double half = kBarWidth / 2;
        p->setPen(kDim);
        p->drawText(QRectF(kBarLeft, r.top, 60, 13), Qt::AlignLeft | Qt::AlignVCenter, r.label);
        p->setPen(legend);
        p->drawText(QRectF(kBarLeft + 56, r.top, kBarWidth - 56, 13), Qt::AlignRight | Qt::AlignVCenter, r.text);

        p->fillRect(QRectF(kBarLeft, trough_y, kBarWidth, kBarHeight), kTrough);
        p->setPen(QPen(kGrid, 1));
        p->drawRect(QRectF(kBarLeft, trough_y, kBarWidth, kBarHeight));
        for (int i = -2; i <= 2; ++i) {  // -6 -3 0 +3 +6 dB, or -1 -0.5 0 +0.5 +1
            const double x = mid + half * i / 2.0;
            p->setPen(QPen(i == 0 ? kDim : kGrid, 1));
            p->drawLine(QPointF(x, trough_y + 1), QPointF(x, trough_y + kBarHeight - 1));
        }
        if (stereo_lock_has_reading(r.in)) {
            const double x = mid + half * r.in;
            // Both bars fill from zero to the cursor.
            QColor fill = kPointer;
            fill.setAlphaF(bypassed_ ? 0.2 : 0.45);
            p->fillRect(QRectF(std::min(mid, x), trough_y + 1, std::abs(x - mid), kBarHeight - 2), fill);
            p->fillRect(QRectF(x - 1.5, trough_y, 3, kBarHeight), cursor);
        }
        if (r.out_shown && stereo_lock_has_reading(r.out)) {
            const double x = mid + half * r.out;
            p->fillRect(QRectF(x - 1, trough_y + 2, 2, 9), kPointer);
        }
    }

    // The target: a downward triangle on the correlation bar's top edge, live with its knob.
    const double tx = kBarLeft + kBarWidth / 2 + kBarWidth / 2 * stereo_lock_corr_fraction(target_);
    const double ty = kCorrRow + 14;
    p->setPen(Qt::NoPen);
    p->setBrush(kTarget);
    p->drawPolygon(QPolygonF({QPointF(tx - 4, ty - 5), QPointF(tx + 4, ty - 5), QPointF(tx, ty)}));

    p->setPen(kDim);
    f.setPixelSize(11);
    p->setFont(f);
    const double sy = kCorrRow + 14 + kBarHeight + 1;
    p->drawText(QRectF(kBarLeft - 2, sy, 24, 13), Qt::AlignLeft, "-1");
    p->drawText(QRectF(kBarLeft + kBarWidth / 2 - 12, sy, 24, 13), Qt::AlignHCenter, "0");
    p->drawText(QRectF(kBarLeft + kBarWidth - 22, sy, 24, 13), Qt::AlignRight, "+1");
}

}  // namespace sonora::ui
