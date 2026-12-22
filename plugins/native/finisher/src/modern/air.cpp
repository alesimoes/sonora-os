// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/air.h"

#include <cmath>

namespace sonora::finisher::modern {

bool air_neutral(const AirAsk& ask) noexcept {
    return (!std::isfinite(ask.db) || ask.db == 0.0f) && high_cut_neutral(ask.cut);
}

bool AirStage::prepare(double sample_rate, std::uint32_t channels) noexcept {
    rate_ = sample_rate;
    channels_ = channels;
    return cut_.prepare(sample_rate, channels);
}

void AirStage::reset() noexcept { cut_.reset(); }

// Inert until PR C (header): the shelf is not built yet; the cut is inert too.
void AirStage::process(float* const* io, std::uint32_t frames, const AirAsk& ask) noexcept {
    if (air_neutral(ask)) return;
    cut_.process(io, frames, ask.cut);
}

}  // namespace sonora::finisher::modern
