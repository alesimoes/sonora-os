// SPDX-License-Identifier: GPL-3.0-or-later
#include "band_monitor.h"

#include <cmath>

namespace sonora::native::stereo_lock {

namespace {
constexpr double kFadeSeconds = 0.010;
}

void BandMonitor::prepare(double sample_rate) noexcept {
    const double n = std::floor(kFadeSeconds * sample_rate + 0.5);
    len_ = n < 1.0 ? 1u : static_cast<std::uint32_t>(n);
    settle();
}

void BandMonitor::settle() noexcept {
    left_ = 0;
    for (std::uint32_t i = 0; i < kWeights; ++i) from_[i] = now_[i] = to_[i];
    active_ = solo_ != 0 || monitor_ != kMonitorStereo;
}

void BandMonitor::set(std::uint32_t solo_mask, std::uint32_t monitor) noexcept {
    if (solo_mask != solo_ || monitor != monitor_) {
        solo_ = solo_mask;
        monitor_ = monitor;
        for (std::uint32_t i = 0; i < kWeights; ++i) from_[i] = now_[i];  // from wherever a running fade got to
        for (std::uint32_t b = 0; b < kBands; ++b) to_[b] = solo_mask == 0 || ((solo_mask >> b) & 1u) != 0 ? 1.0 : 0.0;
        for (std::uint32_t m = 0; m < kMonitorCount; ++m) to_[kBands + m] = m == monitor ? 1.0 : 0.0;
        left_ = len_;
        active_ = true;
    } else if (left_ == 0) {
        active_ = solo_ != 0 || monitor_ != kMonitorStereo;
    }
}

void BandMonitor::advance() noexcept {
    if (left_ == 0) return;
    --left_;
    const double u = 1.0 - static_cast<double>(left_) / static_cast<double>(len_);
    const double w = u * u * (3.0 - 2.0 * u);  // no corner at either end
    for (std::uint32_t i = 0; i < kWeights; ++i) now_[i] = left_ == 0 ? to_[i] : from_[i] + w * (to_[i] - from_[i]);
}

void BandMonitor::mix(double l, double r, double dl, double dr, double& yl, double& yr) const noexcept {
    const double* w = now_ + kBands;
    const double centre = w[kMonitorMid] * 0.5 * (l + r) + w[kMonitorSide] * 0.5 * (l - r);
    yl = w[kMonitorStereo] * l + centre - w[kMonitorRemoved] * dl;
    yr = w[kMonitorStereo] * r + centre - w[kMonitorRemoved] * dr;
}

}  // namespace sonora::native::stereo_lock
