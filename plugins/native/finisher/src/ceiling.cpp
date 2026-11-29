// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/ceiling.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher {

bool Ceiling::prepare(double rate, std::uint32_t channels, std::uint32_t lookahead, double release_seconds) {
    constexpr std::uint32_t kGuard = dsp::LookaheadLimiter::kGuard;
    if (channels == 0 || lookahead < 2 * kGuard || !(rate > 0.0) || !(release_seconds > 0.0)) return false;
    channels_ = channels;
    lookahead_ = lookahead;
    gain_.prepare(lookahead, kGuard);
    // LookaheadGain's release is the share of the distance kept per sample.
    gain_.set_release_coeff(std::exp(-1.0 / (release_seconds * rate)));
    delay_.assign(static_cast<std::size_t>(channels) * (lookahead + 1), 0.0f);
    reset();
    return true;
}

void Ceiling::reset() noexcept SONORA_RT {
    gain_.reset();
    std::fill(delay_.begin(), delay_.end(), 0.0f);
    pos_ = 0;
    min_gain_ = 1.0;
}

void Ceiling::process(float* const* io, std::uint32_t frames) noexcept SONORA_RT {
    const std::uint32_t len = lookahead_ + 1;
    const double target = ceiling_ * kSafetyGain;
    for (std::uint32_t i = 0; i < frames; ++i) {
        double peak = 0.0;
        for (std::uint32_t c = 0; c < channels_; ++c) peak = std::max(peak, std::fabs(static_cast<double>(io[c][i])));
        const double g = gain_.next(peak > target ? target / peak : 1.0);
        min_gain_ = std::min(min_gain_, g);
        const std::uint32_t read = (pos_ + 1) % len;  // written lookahead samples ago
        for (std::uint32_t c = 0; c < channels_; ++c) {
            float* line = delay_.data() + static_cast<std::size_t>(c) * len;
            line[pos_] = io[c][i];
            // g == 1 leaves the sample bit-exact: off, the stage is a delay.
            io[c][i] = g < 1.0 ? static_cast<float>(line[read] * g) : line[read];
        }
        pos_ = read;
    }
}

double Ceiling::take_reduction_db() noexcept SONORA_RT {
    const double db = -20.0 * std::log10(std::max(min_gain_, 1e-6));
    min_gain_ = 1.0;
    return db > 0.0 ? db : 0.0;
}

}  // namespace sonora::finisher
