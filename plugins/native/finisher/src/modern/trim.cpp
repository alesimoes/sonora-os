// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/trim.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher::modern {

void TrimStage::prepare(double sample_rate, std::uint32_t channels, double smoothing_ms) noexcept {
    channels_ = std::min<std::uint32_t>(channels, 2);
    gain_db_.set_ramp_samples(static_cast<std::uint32_t>(std::lround(smoothing_ms * 0.001 * sample_rate)));
    reset();
}

void TrimStage::reset() noexcept {
    gain_db_.reset(0.0);
    asleep_ = true;
}

void TrimStage::process(float* const* io, std::uint32_t frames, float trim_db) noexcept {
    const float want = std::isfinite(trim_db) ? std::clamp(trim_db, kTrimMinDb, kTrimMaxDb) : 0.0f;
    if (asleep_ && want == 0.0f) return;  // bypassed to the bit
    asleep_ = false;
    if (static_cast<double>(want) != gain_db_.target()) gain_db_.set_target(want);
    const bool moving = gain_db_.moving();
    double g = std::pow(10.0, gain_db_.current() / 20.0);
    for (std::uint32_t i = 0; i < frames; ++i) {
        if (moving) g = std::pow(10.0, gain_db_.next() / 20.0);
        for (std::uint32_t c = 0; c < channels_; ++c) {
            const double x = std::isfinite(io[c][i]) ? static_cast<double>(io[c][i]) : 0.0;
            io[c][i] = static_cast<float>(x * g);
        }
    }
    if (want == 0.0f && !gain_db_.moving()) asleep_ = true;
}

}  // namespace sonora::finisher::modern
