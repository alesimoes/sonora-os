// SPDX-License-Identifier: GPL-3.0-or-later
#include "stereo_lock_math.h"

#include <cmath>

#include "stereo_lock_layout.h"

namespace sonora::ui {
namespace {
constexpr double kRibbonLeft = 48.0;
constexpr double kPxPerDecade = 368.0;
constexpr double kRibbonMinHz = 20.0;
}  // namespace

int StereoLockMath::balance() const { return kStereoLockBalance; }
int StereoLockMath::correlation() const { return kStereoLockCorrelation; }
int StereoLockMath::width() const { return kStereoLockWidth; }
int StereoLockMath::reduction() const { return kStereoLockReduction; }
int StereoLockMath::point(int series, int band) const { return stereo_lock_point(series, band); }
QStringList StereoLockMath::keys() const {
    QStringList out;
    for (const std::string& key : stereo_lock_keys()) out.push_back(QString::fromStdString(key));
    return out;
}
QStringList StereoLockMath::otherBands(const QString& key) const {
    QStringList out;
    const int band = key.size() > 3 && key[0] == QLatin1Char('b') && key[2] == QLatin1Char('_') ? key[1].digitValue() : 0;
    // SOLO is a choice of bands: linked, it would say nothing.
    if (band < 1 || band > kStereoLockBands || key.endsWith(QLatin1String("_solo"))) return out;
    for (int b = 1; b <= kStereoLockBands; ++b)
        if (b != band) out.push_back(QStringLiteral("b%1").arg(b) + key.mid(2));
    return out;
}
double StereoLockMath::convertedAttack(double position) const { return stereo_lock_converted_attack(position); }
double StereoLockMath::convertedRelease(double position) const { return stereo_lock_converted_release(position); }
double StereoLockMath::convertedRange(double position) const { return stereo_lock_converted_range(position); }
QString StereoLockMath::curveId(int which) const { return QString::fromLatin1(stereo_lock_curve_id(which)); }
QString StereoLockMath::bandKey(int band, const QString& what) const {
    return QString::fromStdString(stereo_lock_band_key(band, what.toStdString().c_str()));
}
QString StereoLockMath::xoverKey(int marker) const { return QString::fromStdString(stereo_lock_xover_key(marker)); }
double StereoLockMath::hzOfPosition(double position) const { return stereo_lock_hz_of_position(position); }
double StereoLockMath::positionOfHz(double hz) const { return stereo_lock_position_of_hz(hz); }
double StereoLockMath::markerHz(double wantedHz, double lowerHz, double upperHz) const {
    return stereo_lock_marker_hz(wantedHz, lowerHz, upperHz);
}
double StereoLockMath::xOfHz(double hz) const { return kRibbonLeft + kPxPerDecade * std::log10(hz / kRibbonMinHz); }
double StereoLockMath::hzOfX(double x) const { return kRibbonMinHz * std::pow(10.0, (x - kRibbonLeft) / kPxPerDecade); }
QString StereoLockMath::hzText(double hz) const { return QString::fromStdString(stereo_lock_hz_text(hz)); }
QString StereoLockMath::rangeText(double lowHz, double highHz) const {
    return QString::fromStdString(stereo_lock_range_text(lowHz, highHz));
}

}  // namespace sonora::ui
