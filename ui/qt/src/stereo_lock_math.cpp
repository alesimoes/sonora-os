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

int StereoLockMath::balanceIn() const { return kStereoLockBalanceIn; }
int StereoLockMath::balanceOut() const { return kStereoLockBalanceOut; }
int StereoLockMath::corrIn() const { return kStereoLockCorrIn; }
int StereoLockMath::corrOut() const { return kStereoLockCorrOut; }
QString StereoLockMath::telemetryCurve() const { return QString::fromLatin1(kStereoLockTelemetryCurve); }
int StereoLockMath::slot(int band, int which) const { return stereo_lock_slot(band, which); }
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
