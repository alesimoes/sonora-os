// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/mastering2/input_check.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::mastering2 {

namespace {
constexpr std::uint32_t kRunLength = 4;
constexpr std::uint32_t kRunsForClipped = 10;
constexpr double kSameLevel = 1e-4;    // relative, 0.001 dB: one ceiling
constexpr double kLowestClip = 0.05;   // -26 dBFS: a clipped mix turned down is still found
constexpr double kLimitedPeakDb = -1.0;
constexpr double kLimitedRatioDb = 9.0;
constexpr double kLimitedSeconds = 3.0;
}  // namespace

void InputCheck::reset() noexcept {
    for (Channel& c : ch_) c = Channel{};
    peak_ = 0.0;
    runs_ = 0;
}

void InputCheck::process(const float* const* in, std::uint32_t channels, std::uint32_t frames) noexcept {
    for (std::uint32_t c = 0; c < channels && c < 2; ++c) {
        Channel& s = ch_[c];
        for (std::uint32_t i = 0; i < frames; ++i) {
            const float x = in[c][i];
            const double a = std::fabs(static_cast<double>(x));
            if (a > peak_) {
                // Runs under a peak that has just been passed were not at the
                // ceiling.
                if (a > peak_ * (1.0 + kSameLevel)) runs_ = 0;
                peak_ = a;
            }
            s.run = x == s.last ? s.run + 1 : 1;
            s.last = x;
            if (s.run == kRunLength && a > kLowestClip && a >= peak_ * (1.0 - kSameLevel)) ++runs_;
        }
    }
}

InputState InputCheck::state(double integrated_lufs, double seconds) const noexcept {
    if (runs_ >= kRunsForClipped) return kInputClipped;
    const double peak_db = dsp::gain_to_db(peak_);
    if (seconds >= kLimitedSeconds && integrated_lufs > -70.0 && peak_db >= kLimitedPeakDb &&
        peak_db - integrated_lufs < kLimitedRatioDb) {
        return kInputLimited;
    }
    return kInputOk;
}

}  // namespace sonora::native::mastering2
