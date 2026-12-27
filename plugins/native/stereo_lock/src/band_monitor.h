// SPDX-License-Identifier: GPL-3.0-or-later
//
// What reaches AS Stereo Lock's output (ADR-0388): the bands' solos and the
// MONITOR choice, as ten weights crossfaded over 10 ms. `Removed` is the
// bands' sum minus the corrected sum. While neither is in use it is not
// asked, so the output is the plain sum, bit for bit.
#pragma once

#include <cstdint>

#include "sonora/native/stereo_lock.h"
#include "sonora/rt.h"

namespace sonora::native::stereo_lock {

class BandMonitor {
public:
    // Not real-time.
    void prepare(double sample_rate) noexcept;
    // Ends a fade where it was going.
    void settle() noexcept;

    // Control rate. solo_mask: bit b is band b's SOLO.
    void set(std::uint32_t solo_mask, std::uint32_t monitor) noexcept SONORA_RT;
    // True when the output is not the plain sum.
    bool active() const noexcept { return active_; }
    // Per sample while active, before the bands are weighted.
    void advance() noexcept SONORA_RT;
    double band(std::uint32_t b) const noexcept { return now_[b]; }
    // l, r: the soloed bands corrected; dl, dr: the corrections in them.
    void mix(double l, double r, double dl, double dr, double& yl, double& yr) const noexcept SONORA_RT;

private:
    static constexpr std::uint32_t kWeights = kBands + kMonitorCount;
    double from_[kWeights] = {1, 1, 1, 1, 1, 1, 1, 0, 0, 0};
    double to_[kWeights] = {1, 1, 1, 1, 1, 1, 1, 0, 0, 0};
    double now_[kWeights] = {1, 1, 1, 1, 1, 1, 1, 0, 0, 0};
    std::uint32_t solo_ = 0, monitor_ = kMonitorStereo;
    std::uint32_t len_ = 480, left_ = 0;
    bool active_ = false;
};

}  // namespace sonora::native::stereo_lock
