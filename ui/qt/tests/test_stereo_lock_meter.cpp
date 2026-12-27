// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's band meters (stereo_lock_meter_item.h) fed with fake
// readings: what the cursors show, the clamping at the trough's ends, "no
// reading" for a missing or NaN value, the bypass dimming, the smoothing,
// and that the item draws on its own what it was given (pixels checked).
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <cmath>
#include <cstdio>
#include <limits>

#include "stereo_lock_meter_item.h"

using namespace sonora::ui;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

const double kNaN = std::numeric_limits<double>::quiet_NaN();
const QColor kInk(0xef, 0xe6, 0xc8), kDim(0xb3, 0xab, 0x92), kPointer(0x3f, 0xd0, 0xc4);

QImage draw(StereoLockMeterItem& m) {
    QImage img(176, 178, QImage::Format_ARGB32);
    img.fill(QColor(0x23, 0x2c, 0x31));
    QPainter p(&img);
    m.paint(&p);
    return img;
}
// The cursor's row: the middle of the balance trough (y 14..26) and of the correlation one (y 62..74).
QColor balance_at(const QImage& i, int x) { return i.pixelColor(x, 20); }
QColor corr_at(const QImage& i, int x) { return i.pixelColor(x, 68); }

int no_reading() {
    StereoLockMeterItem m;
    m.advance(33);
    CHECK(m.balanceText() == "--" && m.corrText() == "--");
    CHECK(std::isnan(m.shownBalanceIn()));
    const QImage img = draw(m);
    // No cursor anywhere on the trough: nothing of the ink or the dim colour in either row.
    for (int x = 10; x < 166; ++x) {
        CHECK(balance_at(img, x) != kInk && corr_at(img, x) != kInk);
    }
    return 0;
}

int follows_the_feed() {
    StereoLockMeterItem m;
    m.setBalanceIn(1.5);
    m.setBalanceOut(4.5);
    m.setCorrIn(0.5);
    m.setCorrOut(-0.25);
    m.advance(33);  // the first reading appears where it is
    CHECK(m.shownBalanceIn() == 1.5 && m.shownCorrIn() == 0.5);
    CHECK(m.balanceText() == "in +1.5  out +4.5" && m.corrText() == "in 0.50  out -0.25");
    QImage img = draw(m);
    CHECK(balance_at(img, 108) == kInk);   // 88 + 80 * 1.5 / 6
    CHECK(corr_at(img, 128) == kInk);      // 88 + 80 * 0.5
    CHECK(balance_at(img, 148) == kPointer);  // out: 88 + 80 * 4.5 / 6, a 2 px tick
    CHECK(corr_at(img, 68) == kPointer);   // 88 - 80 * 0.25

    // Smoothed at the interface's rate: a step moves 1 - 1/e of the way in 100 ms, never past it.
    m.setBalanceIn(-6.0);
    m.advance(100);
    CHECK(std::fabs(m.shownBalanceIn() - (1.5 + (-6.0 - 1.5) * (1.0 - std::exp(-1.0)))) < 1e-9);
    for (int i = 0; i < 300; ++i) m.advance(33);
    CHECK(std::fabs(m.shownBalanceIn() + 6.0) < 1e-6 && m.shownBalanceIn() >= -6.0);
    return 0;
}

int clamps_and_target() {
    StereoLockMeterItem m;
    m.setBalanceIn(40.0);   // far past +6 dB
    m.setCorrIn(-3.0);      // outside -1..+1
    m.advance(33);
    QImage img = draw(m);
    // The cursor stops at the trough's ends (x 168 and 8), whatever the number.
    CHECK(balance_at(img, 168) == kInk && corr_at(img, 8) == kInk);
    CHECK(m.balanceText() == "in +40.0");  // the readout keeps the true number
    // The target tick follows its knob: a triangle on the correlation bar's top edge.
    m.setTarget(0.5);
    img = draw(m);
    CHECK(img.pixelColor(128, 58) == QColor(0xff, 0xd3, 0x6b));
    m.setTarget(0.0);
    img = draw(m);
    CHECK(img.pixelColor(128, 58) != QColor(0xff, 0xd3, 0x6b) && img.pixelColor(88, 58) == QColor(0xff, 0xd3, 0x6b));
    return 0;
}

int width_and_compression() {
    StereoLockMeterItem m;
    CHECK(m.widthText() == "--" && m.reductionText() == "off");
    m.setWidthIn(-12.0);
    m.setWidthOut(-21.0);
    m.setReductionMid(6.0);
    m.setReductionSide(3.0);
    m.advance(33);
    CHECK(m.widthText() == "in -12.0  out -21.0");
    QImage img = draw(m);
    CHECK(img.pixelColor(88, 118) == kInk);      // 8 + 160 * 18 / 36, the trough at y 112..124
    CHECK(img.pixelColor(48, 118) == kPointer);  // 8 + 160 * 9 / 36
    // Nothing is drawn of a compressor that is off; on, the mid runs above the side.
    CHECK(img.pixelColor(20, 163) != QColor(0xff, 0xd3, 0x6b));
    m.setCompActive(true);
    CHECK(m.reductionText() == "M -6.0  S -3.0");
    img = draw(m);
    CHECK(img.pixelColor(60, 163) == QColor(0xff, 0xd3, 0x6b) && img.pixelColor(100, 163) != QColor(0xff, 0xd3, 0x6b));
    CHECK(img.pixelColor(40, 169) == kPointer && img.pixelColor(60, 169) != kPointer);
    m.setBypassed(true);
    CHECK(m.widthText() == "in -12.0" && m.reductionText() == "--");
    return 0;
}

int missing_values_hide() {
    StereoLockMeterItem m;
    m.setBalanceIn(2.0);
    m.setCorrIn(0.4);
    m.advance(33);
    CHECK(balance_at(draw(m), 115) == kInk);  // 88 + 80 * 2 / 6 = 114.7
    m.setBalanceIn(kNaN);
    // At once, without waiting for a tick: a NaN is "no reading", never a cursor frozen at the last value.
    CHECK(std::isnan(m.shownBalanceIn()) && m.balanceText() == "--");
    CHECK(balance_at(draw(m), 115) != kInk);
    CHECK(m.corrText() != "--");
    m.setBalanceIn(2.0);
    m.advance(33);
    m.setBalanceIn(-1000.0);  // the processor's sentinel under -90 dBFS: same as a NaN
    CHECK(std::isnan(m.shownBalanceIn()) && m.balanceText() == "--");
    m.setBalanceIn(-3.0);
    m.advance(33);  // back: it appears at -3, not swept in from +2
    CHECK(m.shownBalanceIn() == -3.0);
    return 0;
}

int bypass_and_skipped_stages() {
    StereoLockMeterItem m;
    m.setBalanceIn(1.5);
    m.setBalanceOut(4.5);
    m.setCorrIn(0.5);
    m.setCorrOut(0.75);
    m.advance(33);
    // A stage the processor skips has no "out": the readout and the tick go.
    m.setBalanceActive(false);
    CHECK(m.balanceText() == "in +1.5" && m.corrText() == "in 0.50  out 0.75");
    CHECK(balance_at(draw(m), 148) != kPointer);
    m.setBalanceActive(true);
    m.setCorrActive(false);
    CHECK(m.corrText() == "in 0.50" && corr_at(draw(m), 148) != kPointer);
    m.setCorrActive(true);
    // Bypassed: the in cursors dim, no out anywhere; the in values stay (the processor still measures them).
    m.setBypassed(true);
    QImage img = draw(m);
    CHECK(m.balanceText() == "in +1.5" && m.corrText() == "in 0.50");
    CHECK(balance_at(img, 108) == kDim && corr_at(img, 128) == kDim);
    CHECK(balance_at(img, 148) != kPointer && corr_at(img, 148) != kPointer);
    m.setBypassed(false);
    img = draw(m);
    CHECK(balance_at(img, 108) == kInk && balance_at(img, 148) == kPointer);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (no_reading() || follows_the_feed() || clamps_and_target() || width_and_compression() || missing_values_hide() || bypass_and_skipped_stages()) return 1;
    std::printf("stereo_lock_meter: ok\n");
    return 0;
}
