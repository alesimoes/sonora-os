// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/high_cut.h"

#include <cmath>

namespace sonora::finisher::modern {

bool high_cut_neutral(const HighCutAsk& ask) noexcept {
    return !std::isfinite(ask.hz) || ask.hz >= kHighCutOffHz;
}

bool HighCutStage::prepare(double sample_rate, std::uint32_t channels) noexcept {
    rate_ = sample_rate;
    channels_ = channels;
    return sample_rate > 0.0 && channels > 0;
}

void HighCutStage::reset() noexcept {}

// Inert until PR C (header): no value touches the buffer.
void HighCutStage::process(float* const*, std::uint32_t, const HighCutAsk&) noexcept {}

}  // namespace sonora::finisher::modern
