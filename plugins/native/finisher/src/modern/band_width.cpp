// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/band_width.h"

#include <cmath>

namespace sonora::finisher::modern {

namespace {

bool at(float v, float neutral) noexcept { return !std::isfinite(v) || v == neutral; }

}  // namespace

bool width_neutral(const WidthAsk& ask) noexcept {
    return (!std::isfinite(ask.mono_hz) || ask.mono_hz <= kMonoOffHz) && at(ask.low_percent, kWidthNeutralPercent) &&
           at(ask.high_percent, kWidthNeutralPercent);
}

bool BandWidthStage::prepare(double sample_rate, std::uint32_t channels) noexcept {
    rate_ = sample_rate;
    channels_ = channels;
    return sample_rate > 0.0 && channels > 0;
}

void BandWidthStage::reset() noexcept {}

// Inert until PR C (header): no value touches the buffer.
void BandWidthStage::process(float* const*, std::uint32_t, const WidthAsk&) noexcept {}

}  // namespace sonora::finisher::modern
